#pragma once

#include <csignal>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "nir/frame.hpp"
#include "nir/log.hpp"
#include "nir/net.hpp"
#include "nir/shaper.hpp"
#include "nir/tls.hpp"

namespace nir::server {

class FrameLog {
public:
    bool open(const std::string& path);
    void record(int conn, std::string_view name, std::string_view direction, const FrameInfo& info);

private:
    CsvLog log_;
};

class Relay {
public:
    Relay(net::Socket listener, tls::Context tls, ShaperConfig shaper, FrameLog& frames, std::string metrics_path);

    void run();
    void stop() { running_ = 0; }

private:
    struct Pending {
        std::vector<std::uint8_t> bytes;
        FrameInfo info;
    };

    struct Client {
        Client(int client_id, tls::Connection conn, const ShaperConfig& config, TimePoint now)
            : id(client_id), tls(std::move(conn)), shaper(config, now) {}

        int id;
        tls::Connection tls;
        Shaper shaper;
        std::string name;
        FrameReader in;
        std::deque<Pending> out;
        bool closing = false;
    };

    void accept_new();
    void service(Client& client);
    void read_from(Client& client);
    void handle_frame(Client& from, const Frame& frame);
    void forward(const Client& from, const Frame& frame);
    void collect(Client& client, TimePoint now);
    void flush(Client& client);
    int poll_timeout(TimePoint now) const;
    void drop_closed();
    void write_metrics(const Client& client);

    net::Socket listener_;
    tls::Context tls_;
    ShaperConfig shaper_config_;
    FrameLog& frames_;
    CsvLog metrics_;
    std::vector<std::unique_ptr<Client>> clients_;
    int next_id_ = 1;
    volatile std::sig_atomic_t running_ = 1;
};

}
