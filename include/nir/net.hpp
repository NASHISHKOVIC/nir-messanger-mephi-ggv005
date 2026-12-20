#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace nir::net {

class Socket {
public:
    Socket() = default;
    explicit Socket(int fd) : fd_(fd) {}
    ~Socket() { close(); }

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept : fd_(other.release()) {}
    Socket& operator=(Socket&& other) noexcept;

    int fd() const { return fd_; }
    bool valid() const { return fd_ >= 0; }
    int release();
    void close();

private:
    int fd_ = -1;
};

std::expected<Socket, std::string> listen_tcp(std::uint16_t port);
std::expected<Socket, std::string> connect_tcp(const std::string& host, std::uint16_t port);
std::optional<Socket> accept_client(const Socket& listener);

std::optional<std::uint16_t> parse_port(std::string_view text);
bool set_nonblocking(int fd);
bool set_nodelay(int fd);
std::string error_text(int err);

enum class IoStatus { Ok, WouldBlock, Closed, Error };

struct IoResult {
    IoStatus status;
    std::size_t bytes = 0;
};

IoResult read_some(int fd, std::span<char> buf);
IoResult write_some(int fd, std::span<const char> data);

class LineBuffer {
public:
    void append(std::span<const char> data);
    std::optional<std::string> next_line();
    std::size_t pending() const { return data_.size(); }

    static constexpr std::size_t kMaxLine = 64 * 1024;

private:
    std::string data_;
};

}
