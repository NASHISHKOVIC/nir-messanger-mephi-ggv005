#include "nir/tls.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <climits>
#include <openssl/err.h>
#include <openssl/x509v3.h>

namespace nir::tls {

namespace {

std::expected<SSL_CTX*, std::string> make_base_context() {
    SSL_CTX* ctx = SSL_CTX_new(TLS_method());
    if (ctx == nullptr) {
        return std::unexpected("SSL_CTX_new: " + last_error());
    }
    if (SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(ctx, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_ciphersuites(ctx, kCipherSuite) != 1) {
        std::string error = last_error();
        SSL_CTX_free(ctx);
        return std::unexpected("настройка TLS 1.3: " + error);
    }
    SSL_CTX_set_mode(ctx, SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    return ctx;
}

bool is_ip_address(const std::string& host) {
    in_addr addr{};
    return inet_pton(AF_INET, host.c_str(), &addr) == 1;
}

int clamp_size(std::size_t size) {
    return size > static_cast<std::size_t>(INT_MAX) ? INT_MAX : static_cast<int>(size);
}

}

std::string last_error() {
    unsigned long code = ERR_get_error();
    if (code == 0) {
        return "нет подробностей";
    }
    char text[256];
    ERR_error_string_n(code, text, sizeof(text));
    ERR_clear_error();
    return text;
}

std::expected<Context, std::string> Context::server(const std::string& cert_file, const std::string& key_file) {
    auto base = make_base_context();
    if (!base) {
        return std::unexpected(base.error());
    }
    Context context(*base);
    SSL_CTX* ctx = context.get();

    if (SSL_CTX_use_certificate_chain_file(ctx, cert_file.c_str()) != 1) {
        return std::unexpected("сертификат " + cert_file + ": " + last_error());
    }
    if (SSL_CTX_use_PrivateKey_file(ctx, key_file.c_str(), SSL_FILETYPE_PEM) != 1) {
        return std::unexpected("ключ " + key_file + ": " + last_error());
    }
    if (SSL_CTX_check_private_key(ctx) != 1) {
        return std::unexpected("ключ не подходит к сертификату: " + last_error());
    }
    SSL_CTX_set_num_tickets(ctx, 0);
    return context;
}

std::expected<Context, std::string> Context::client(const std::string& ca_file) {
    auto base = make_base_context();
    if (!base) {
        return std::unexpected(base.error());
    }
    Context context(*base);
    SSL_CTX* ctx = context.get();

    if (SSL_CTX_load_verify_locations(ctx, ca_file.c_str(), nullptr) != 1) {
        return std::unexpected("сертификат сервера " + ca_file + ": " + last_error());
    }
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
    return context;
}

std::expected<Connection, std::string> Connection::accept(const Context& ctx, net::Socket sock) {
    SSL* ssl = SSL_new(ctx.get());
    if (ssl == nullptr) {
        return std::unexpected("SSL_new: " + last_error());
    }
    Connection conn(std::move(sock), ssl);
    if (SSL_set_fd(ssl, conn.fd()) != 1) {
        return std::unexpected("SSL_set_fd: " + last_error());
    }
    SSL_set_accept_state(ssl);
    return conn;
}

std::expected<Connection, std::string> Connection::connect(const Context& ctx, net::Socket sock,
                                                           const std::string& host) {
    SSL* ssl = SSL_new(ctx.get());
    if (ssl == nullptr) {
        return std::unexpected("SSL_new: " + last_error());
    }
    Connection conn(std::move(sock), ssl);
    if (SSL_set_fd(ssl, conn.fd()) != 1) {
        return std::unexpected("SSL_set_fd: " + last_error());
    }

    if (is_ip_address(host)) {
        if (X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), host.c_str()) != 1) {
            return std::unexpected("адрес для проверки сертификата: " + last_error());
        }
    } else {
        const long sni = SSL_ctrl(ssl, SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name,
                                  const_cast<char*>(host.c_str()));
        if (SSL_set1_host(ssl, host.c_str()) != 1 || sni != 1) {
            return std::unexpected("имя для проверки сертификата: " + last_error());
        }
    }

    SSL_set_connect_state(ssl);
    return conn;
}

Status Connection::status_of(int rc) {
    int err = SSL_get_error(ssl_.get(), rc);
    switch (err) {
    case SSL_ERROR_WANT_READ:
        return Status::WantRead;
    case SSL_ERROR_WANT_WRITE:
        return Status::WantWrite;
    case SSL_ERROR_ZERO_RETURN:
        return Status::Closed;
    case SSL_ERROR_SYSCALL:
        if (errno == 0 || errno == ECONNRESET || errno == EPIPE) {
            return Status::Closed;
        }
        return Status::Error;
    default:
        return Status::Error;
    }
}

Status Connection::handshake() {
    if (established_) {
        return Status::Ok;
    }
    ERR_clear_error();
    errno = 0;
    int rc = SSL_do_handshake(ssl_.get());
    if (rc == 1) {
        established_ = true;
        wants_write_ = false;
        return Status::Ok;
    }
    Status status = status_of(rc);
    wants_write_ = status == Status::WantWrite;
    return status;
}

Result Connection::read(std::span<std::uint8_t> buf) {
    ERR_clear_error();
    errno = 0;
    int n = SSL_read(ssl_.get(), buf.data(), clamp_size(buf.size()));
    if (n > 0) {
        return {Status::Ok, static_cast<std::size_t>(n)};
    }
    Status status = status_of(n);
    if (status == Status::WantWrite) {
        wants_write_ = true;
    }
    return {status};
}

Result Connection::write(std::span<const std::uint8_t> data) {
    ERR_clear_error();
    errno = 0;
    int n = SSL_write(ssl_.get(), data.data(), clamp_size(data.size()));
    if (n > 0) {
        wants_write_ = false;
        return {Status::Ok, static_cast<std::size_t>(n)};
    }
    Status status = status_of(n);
    wants_write_ = status == Status::WantWrite;
    return {status};
}

void Connection::shutdown() {
    if (established_) {
        ERR_clear_error();
        SSL_shutdown(ssl_.get());
    }
}

std::string Connection::description() const {
    std::string text = SSL_get_version(ssl_.get());
    const SSL_CIPHER* cipher = SSL_get_current_cipher(ssl_.get());
    if (cipher != nullptr) {
        text += ", ";
        text += SSL_CIPHER_get_name(cipher);
    }
    return text;
}

}
