#include "nir/relay.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <poll.h>

namespace nir::server {

Relay::Relay(net::Socket listener, tls::Context tls, ShaperConfig shaper, FrameLog& frames,
             std::string metrics_path)
    : listener_(std::move(listener)), tls_(std::move(tls)), shaper_config_(shaper), frames_(frames) {
    metrics_.open(metrics_path, Metrics::csv_header());
}

void Relay::run() {
    std::vector<pollfd> fds;

    while (running_) {
        fds.clear();
        fds.push_back({listener_.fd(), POLLIN, 0});
        for (const auto& c : clients_) {
            short events = POLLIN;
            if (!c->out.empty() || c->tls.wants_write()) {
                events = static_cast<short>(events | POLLOUT);
            }
            fds.push_back({c->tls.fd(), events, 0});
        }

        int ready = ::poll(fds.data(), fds.size(), poll_timeout(Clock::now()));
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::cerr << "poll: " << net::error_text(errno) << '\n';
            break;
        }

        const std::size_t known = clients_.size();
        for (std::size_t i = 0; i < known; ++i) {
            if (fds[i + 1].revents != 0) {
                service(*clients_[i]);
            }
        }

        if (fds[0].revents & POLLIN) {
            accept_new();
        }

        const TimePoint now = Clock::now();
        for (auto& c : clients_) {
            if (c->tls.established() && !c->closing) {
                collect(*c, now);
                flush(*c);
            }
        }

        drop_closed();
    }

    for (auto& c : clients_) {
        c->tls.shutdown();
        write_metrics(*c);
    }
}

int Relay::poll_timeout(TimePoint now) const {
    std::optional<TimePoint> earliest;
    for (const auto& c : clients_) {
        if (!c->tls.established()) {
            continue;
        }
        if (auto deadline = c->shaper.next_deadline()) {
            if (!earliest || *deadline < *earliest) {
                earliest = deadline;
            }
        }
    }
    if (!earliest) {
        return -1;
    }
    if (*earliest <= now) {
        return 0;
    }
    const auto wait = std::chrono::ceil<std::chrono::milliseconds>(*earliest - now);
    return static_cast<int>(std::min<long long>(wait.count(), 60'000));
}

void Relay::accept_new() {
    while (auto sock = net::accept_client(listener_)) {
        auto conn = tls::Connection::accept(tls_, std::move(*sock));
        if (!conn) {
            std::cerr << "TLS: " << conn.error() << '\n';
            continue;
        }
        const int id = next_id_++;
        std::cout << "соединение " << id << ": подключение\n";
        clients_.push_back(std::make_unique<Client>(id, std::move(*conn), shaper_config_, Clock::now()));
        service(*clients_.back());
    }
}

void Relay::service(Client& client) {
    if (!client.tls.established()) {
        tls::Status status = client.tls.handshake();
        if (status == tls::Status::Ok) {
            std::cout << "соединение " << client.id << ": " << client.tls.description() << '\n';
        } else if (status == tls::Status::Closed || status == tls::Status::Error) {
            std::cerr << "соединение " << client.id << ": рукопожатие TLS не удалось: " << tls::last_error()
                      << '\n';
            client.closing = true;
            return;
        } else {
            return;
        }
    }
    read_from(client);
    flush(client);
}

void Relay::read_from(Client& client) {
    std::array<std::uint8_t, kMaxFrameSize + 64> buf;

    while (!client.closing) {
        tls::Result r = client.tls.read(buf);
        if (r.status == tls::Status::Ok) {
            client.in.append(std::span(buf.data(), r.bytes));
            continue;
        }
        if (r.status == tls::Status::Closed || r.status == tls::Status::Error) {
            client.closing = true;
        }
        break;
    }

    while (true) {
        auto next = client.in.next();
        if (!next) {
            std::cerr << "соединение " << client.id << ": " << next.error() << '\n';
            client.closing = true;
            return;
        }
        if (!*next) {
            return;
        }
        handle_frame(client, **next);
    }
}

void Relay::handle_frame(Client& from, const Frame& frame) {
    frames_.record(from.id, from.name, "in", info_of(frame));

    switch (frame.type) {
    case FrameType::Dummy:
        return;
    case FrameType::Hello:
        from.name = to_text(frame.payload);
        std::cout << "соединение " << from.id << ": " << from.name << " в чате\n";
        return;
    default:
        if (!from.name.empty()) {
            forward(from, frame);
        }
        return;
    }
}

void Relay::forward(const Client& from, const Frame& frame) {
    const TimePoint now = Clock::now();
    for (auto& c : clients_) {
        if (c.get() == &from || c->closing || c->name.empty()) {
            continue;
        }
        c->shaper.enqueue(frame, now);
    }
}

void Relay::collect(Client& client, TimePoint now) {
    for (Frame& frame : client.shaper.poll_due(now)) {
        client.out.push_back({encode(frame), info_of(frame)});
    }
}

void Relay::flush(Client& client) {
    while (!client.out.empty() && !client.closing) {
        Pending& next = client.out.front();
        tls::Result r = client.tls.write(next.bytes);
        if (r.status == tls::Status::Ok) {
            frames_.record(client.id, client.name, "out", next.info);
            client.out.pop_front();
            continue;
        }
        if (r.status == tls::Status::Closed || r.status == tls::Status::Error) {
            client.closing = true;
        }
        return;
    }
}

void Relay::drop_closed() {
    for (const auto& c : clients_) {
        if (c->closing) {
            std::cout << "соединение " << c->id << ": отключение"
                      << (c->name.empty() ? "" : " (" + c->name + ")") << '\n';
            write_metrics(*c);
        }
    }
    std::erase_if(clients_, [](const auto& c) { return c->closing; });
}

void Relay::write_metrics(const Client& client) {
    const Metrics& m = client.shaper.metrics();
    std::cout << "  сервер -> " << (client.name.empty() ? "?" : client.name) << ": " << m.summary() << '\n';
    if (metrics_.is_open()) {
        metrics_.row({m.csv_row("server->" + client.name, mode_name(shaper_config_.mode))});
    }
}

}
