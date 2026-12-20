#include "nir/net.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

namespace nir::net {

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = other.release();
    }
    return *this;
}

int Socket::release() {
    int fd = fd_;
    fd_ = -1;
    return fd;
}

void Socket::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

std::string error_text(int err) {
    return std::strerror(err);
}

std::optional<std::uint16_t> parse_port(std::string_view text) {
    unsigned value = 0;
    auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size() || value == 0 || value > 65535) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(value);
}

bool set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return false;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool set_nodelay(int fd) {
    int yes = 1;
    return setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes)) == 0;
}

std::expected<Socket, std::string> listen_tcp(std::uint16_t port) {
    Socket sock(::socket(AF_INET, SOCK_STREAM, 0));
    if (!sock.valid()) {
        return std::unexpected("socket: " + error_text(errno));
    }

    int yes = 1;
    setsockopt(sock.fd(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (::bind(sock.fd(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        return std::unexpected("bind на порт " + std::to_string(port) + ": " + error_text(errno));
    }
    if (::listen(sock.fd(), SOMAXCONN) < 0) {
        return std::unexpected("listen: " + error_text(errno));
    }
    if (!set_nonblocking(sock.fd())) {
        return std::unexpected("fcntl: " + error_text(errno));
    }
    return sock;
}

std::expected<Socket, std::string> connect_tcp(const std::string& host, std::uint16_t port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* found = nullptr;
    std::string service = std::to_string(port);
    int rc = ::getaddrinfo(host.c_str(), service.c_str(), &hints, &found);
    if (rc != 0) {
        return std::unexpected("адрес " + host + ": " + gai_strerror(rc));
    }

    std::string last_error = "нет адресов";
    for (addrinfo* ai = found; ai != nullptr; ai = ai->ai_next) {
        Socket sock(::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol));
        if (!sock.valid()) {
            last_error = error_text(errno);
            continue;
        }
        if (::connect(sock.fd(), ai->ai_addr, ai->ai_addrlen) == 0) {
            ::freeaddrinfo(found);
            if (!set_nonblocking(sock.fd()) || !set_nodelay(sock.fd())) {
                return std::unexpected("настройка сокета: " + error_text(errno));
            }
            return sock;
        }
        last_error = error_text(errno);
    }

    ::freeaddrinfo(found);
    return std::unexpected("connect к " + host + ":" + service + ": " + last_error);
}

std::optional<Socket> accept_client(const Socket& listener) {
    int fd = ::accept(listener.fd(), nullptr, nullptr);
    if (fd < 0) {
        return std::nullopt;
    }
    Socket client(fd);
    if (!set_nonblocking(client.fd()) || !set_nodelay(client.fd())) {
        return std::nullopt;
    }
    return client;
}

IoResult read_some(int fd, std::span<char> buf) {
    ssize_t n = ::read(fd, buf.data(), buf.size());
    if (n > 0) {
        return {IoStatus::Ok, static_cast<std::size_t>(n)};
    }
    if (n == 0) {
        return {IoStatus::Closed};
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return {IoStatus::WouldBlock};
    }
    return {IoStatus::Error};
}

IoResult write_some(int fd, std::span<const char> data) {
    ssize_t n = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
    if (n >= 0) {
        return {IoStatus::Ok, static_cast<std::size_t>(n)};
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return {IoStatus::WouldBlock};
    }
    if (errno == EPIPE || errno == ECONNRESET) {
        return {IoStatus::Closed};
    }
    return {IoStatus::Error};
}

void LineBuffer::append(std::span<const char> data) {
    data_.append(data.data(), data.size());
}

std::optional<std::string> LineBuffer::next_line() {
    auto pos = data_.find('\n');
    if (pos == std::string::npos) {
        if (data_.size() > kMaxLine) {
            std::string line = std::move(data_);
            data_.clear();
            return line;
        }
        return std::nullopt;
    }

    std::string line = data_.substr(0, pos);
    data_.erase(0, pos + 1);
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return line;
}

}
