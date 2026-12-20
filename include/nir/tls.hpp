#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <openssl/ssl.h>
#include <span>
#include <string>

#include "nir/net.hpp"

namespace nir::tls {

inline constexpr const char* kCipherSuite = "TLS_AES_128_GCM_SHA256";

std::string last_error();

class Context {
public:
    static std::expected<Context, std::string> server(const std::string& cert_file, const std::string& key_file);
    static std::expected<Context, std::string> client(const std::string& ca_file);

    SSL_CTX* get() const { return ctx_.get(); }

private:
    struct Free {
        void operator()(SSL_CTX* ctx) const { SSL_CTX_free(ctx); }
    };

    explicit Context(SSL_CTX* ctx) : ctx_(ctx) {}

    std::unique_ptr<SSL_CTX, Free> ctx_;
};

enum class Status { Ok, WantRead, WantWrite, Closed, Error };

struct Result {
    Status status;
    std::size_t bytes = 0;
};

class Connection {
public:
    static std::expected<Connection, std::string> accept(const Context& ctx, net::Socket sock);
    static std::expected<Connection, std::string> connect(const Context& ctx, net::Socket sock,
                                                          const std::string& host);

    Status handshake();
    Result read(std::span<std::uint8_t> buf);
    Result write(std::span<const std::uint8_t> data);
    void shutdown();

    int fd() const { return sock_.fd(); }
    bool established() const { return established_; }
    bool wants_write() const { return wants_write_; }
    std::string description() const;

private:
    struct Free {
        void operator()(SSL* ssl) const { SSL_free(ssl); }
    };

    Connection(net::Socket sock, SSL* ssl) : sock_(std::move(sock)), ssl_(ssl) {}
    Status status_of(int rc);

    net::Socket sock_;
    std::unique_ptr<SSL, Free> ssl_;
    bool established_ = false;
    bool wants_write_ = false;
};

}
