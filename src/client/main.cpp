#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <deque>
#include <fstream>
#include <iostream>
#include <iterator>
#include <openssl/opensslv.h>
#include <optional>
#include <poll.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "console.hpp"
#include "messages.hpp"
#include "nir/config.hpp"
#include "nir/log.hpp"
#include "nir/net.hpp"
#include "nir/shaper.hpp"
#include "nir/tls.hpp"

namespace {

using namespace std::chrono_literals;

constexpr auto kVoiceFrameInterval = 20ms;

volatile std::sig_atomic_t g_stop = 0;

void on_signal(int) {
    g_stop = 1;
}

int fail(const std::string& message) {
    std::cerr << "nir_client: " << message << '\n';
    return 1;
}

bool finish_handshake(nir::tls::Connection& conn) {
    const auto deadline = nir::Clock::now() + 10s;
    while (nir::Clock::now() < deadline) {
        nir::tls::Status status = conn.handshake();
        if (status == nir::tls::Status::Ok) {
            return true;
        }
        if (status != nir::tls::Status::WantRead && status != nir::tls::Status::WantWrite) {
            std::cerr << "рукопожатие TLS не удалось: " << nir::tls::last_error() << '\n';
            return false;
        }
        short events = status == nir::tls::Status::WantWrite ? POLLOUT : POLLIN;
        pollfd fd{conn.fd(), events, 0};
        ::poll(&fd, 1, 1000);
    }
    std::cerr << "рукопожатие TLS: истекло время ожидания\n";
    return false;
}

std::optional<std::vector<std::uint8_t>> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

struct Settings {
    std::string name;
    std::string log_dir;
    std::string recv_dir;
    bool auto_read = true;
};

class Session {
public:
    Session(Settings settings, nir::tls::Connection conn, const nir::ShaperConfig& shaper)
        : settings_(std::move(settings)),
          tls_(std::move(conn)),
          shaper_(shaper, nir::Clock::now()),
          rng_(shaper.seed + 1) {
        labels_.open(settings_.log_dir + "/labels_" + settings_.name + ".csv");
    }

    int run();
    const nir::Metrics& metrics() const { return shaper_.metrics(); }
    void close() { tls_.shutdown(); }

private:
    struct Pending {
        std::vector<std::uint8_t> bytes;
    };

    struct VoiceStream {
        std::uint32_t msg_id = 0;
        std::vector<std::size_t> sizes;
        std::size_t next = 0;
        nir::TimePoint due;
    };

    std::uint32_t next_id() { return next_msg_id_++; }
    void send(nir::Frame frame) { shaper_.enqueue(std::move(frame), nir::Clock::now()); }

    int poll_timeout(nir::TimePoint now) const;
    bool read_socket();
    void read_stdin();
    void execute(const nir::client::Command& command);
    void send_file(nir::FrameType type, const std::string& path);
    void start_voice(std::size_t seconds);
    void pump_voice(nir::TimePoint now);
    void on_received(const nir::client::Received& received);
    std::string save(const nir::client::Received& received);
    void collect(nir::TimePoint now);
    bool flush();
    bool idle() const { return shaper_.queued() == 0 && out_.empty() && !voice_; }

    Settings settings_;
    nir::tls::Connection tls_;
    nir::Shaper shaper_;
    std::mt19937_64 rng_;
    nir::client::LabelLog labels_;
    nir::client::Assembler assembler_;
    nir::FrameReader in_;
    nir::net::LineBuffer input_;
    std::deque<Pending> out_;
    std::optional<VoiceStream> voice_;
    std::uint32_t next_msg_id_ = 1;
    bool input_done_ = false;
};

int Session::run() {
    send(nir::client::make_hello(settings_.name));
    std::cout << "введите /help для списка команд" << std::endl;

    std::array<pollfd, 2> fds{};
    while (!g_stop) {
        fds[0] = {tls_.fd(), POLLIN, 0};
        if (!out_.empty() || tls_.wants_write()) {
            fds[0].events = static_cast<short>(fds[0].events | POLLOUT);
        }
        fds[1] = {input_done_ ? -1 : STDIN_FILENO, POLLIN, 0};

        if (::poll(fds.data(), fds.size(), poll_timeout(nir::Clock::now())) < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::cerr << "poll: " << nir::net::error_text(errno) << '\n';
            return 1;
        }

        if (fds[0].revents != 0 && !read_socket()) {
            std::cout << "сервер закрыл соединение" << std::endl;
            return 1;
        }
        if (fds[1].revents != 0) {
            read_stdin();
        }

        const nir::TimePoint now = nir::Clock::now();
        pump_voice(now);
        collect(now);
        if (!flush()) {
            std::cout << "соединение потеряно" << std::endl;
            return 1;
        }

        if (input_done_ && idle()) {
            break;
        }
    }
    return 0;
}

int Session::poll_timeout(nir::TimePoint now) const {
    std::optional<nir::TimePoint> earliest = shaper_.next_deadline();
    if (voice_ && (!earliest || voice_->due < *earliest)) {
        earliest = voice_->due;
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

bool Session::read_socket() {
    std::array<std::uint8_t, nir::kMaxFrameSize + 64> buf;
    bool open = true;

    while (true) {
        nir::tls::Result r = tls_.read(buf);
        if (r.status == nir::tls::Status::Ok) {
            in_.append(std::span(buf.data(), r.bytes));
            continue;
        }
        if (r.status == nir::tls::Status::Closed || r.status == nir::tls::Status::Error) {
            open = false;
        }
        break;
    }

    while (true) {
        auto next = in_.next();
        if (!next) {
            std::cerr << "ошибка разбора: " << next.error() << '\n';
            return false;
        }
        if (!*next) {
            break;
        }
        if (auto received = assembler_.feed(**next)) {
            on_received(*received);
        }
    }
    return open;
}

void Session::read_stdin() {
    std::array<char, 4096> buf;
    ssize_t n = ::read(STDIN_FILENO, buf.data(), buf.size());
    if (n <= 0) {
        input_done_ = true;
        return;
    }
    input_.append(std::span(buf.data(), static_cast<std::size_t>(n)));
    while (auto line = input_.next_line()) {
        execute(nir::client::parse_command(*line));
        if (input_done_) {
            return;
        }
    }
}

void Session::execute(const nir::client::Command& command) {
    using Kind = nir::client::Command::Kind;

    switch (command.kind) {
    case Kind::Empty:
        return;
    case Kind::Text: {
        const std::uint32_t id = next_id();
        nir::Frame frame = nir::client::make_text(id, command.arg);
        labels_.record(id, "TEXT", 1, frame.payload.size());
        send(std::move(frame));
        std::cout << ">> #" << id << std::endl;
        return;
    }
    case Kind::Typing: {
        const std::uint32_t id = next_id();
        labels_.record(id, "TYPING", 1, 0);
        send(nir::client::make_typing(id));
        return;
    }
    case Kind::Photo:
        send_file(nir::FrameType::Photo, command.arg);
        return;
    case Kind::File:
        send_file(nir::FrameType::File, command.arg);
        return;
    case Kind::Voice:
        start_voice(command.seconds);
        return;
    case Kind::Help:
        std::cout << nir::client::help_text() << std::endl;
        return;
    case Kind::Quit:
        input_done_ = true;
        return;
    case Kind::Invalid:
        std::cout << command.arg << std::endl;
        return;
    }
}

void Session::send_file(nir::FrameType type, const std::string& path) {
    auto data = read_file(path);
    if (!data) {
        std::cout << "не удалось прочитать " << path << std::endl;
        return;
    }
    const std::uint32_t id = next_id();
    auto frames = nir::client::make_file(type, id, *data, shaper_.max_payload());
    labels_.record(id, nir::type_name(type), frames.size(), data->size());
    for (auto& frame : frames) {
        send(std::move(frame));
    }
    std::cout << ">> #" << id << ": " << data->size() << " байт, " << frames.size() << " фреймов" << std::endl;
}

void Session::start_voice(std::size_t seconds) {
    if (voice_) {
        std::cout << "голосовое уже отправляется" << std::endl;
        return;
    }
    VoiceStream stream;
    stream.msg_id = next_id();
    stream.sizes = nir::client::voice_frame_sizes(seconds * nir::client::kVoiceFramesPerSecond, rng_);
    stream.due = nir::Clock::now();

    std::size_t total = 0;
    for (std::size_t s : stream.sizes) {
        total += s;
    }
    labels_.record(stream.msg_id, "VOICE", stream.sizes.size(), total);
    std::cout << ">> #" << stream.msg_id << ": голосовое " << seconds << " с" << std::endl;
    voice_ = std::move(stream);
}

void Session::pump_voice(nir::TimePoint now) {
    while (voice_ && voice_->due <= now) {
        const std::size_t index = voice_->next;
        const bool last = index + 1 == voice_->sizes.size();
        send(nir::client::make_voice_frame(voice_->msg_id, static_cast<std::uint16_t>(index), voice_->sizes[index],
                                           last, rng_));
        voice_->next++;
        voice_->due += kVoiceFrameInterval;
        if (last) {
            voice_.reset();
        }
    }
}

void Session::on_received(const nir::client::Received& received) {
    using Kind = nir::client::Received::Kind;

    std::string saved_to;
    if ((received.kind == Kind::Photo || received.kind == Kind::File) && received.intact) {
        saved_to = save(received);
    }
    std::cout << nir::client::describe(received, saved_to) << std::endl;

    const bool needs_read = received.kind == Kind::Text || received.kind == Kind::Photo ||
                            received.kind == Kind::File || received.kind == Kind::Voice;
    if (settings_.auto_read && needs_read) {
        const std::uint32_t id = next_id();
        labels_.record(id, "READ", 1, 4);
        send(nir::client::make_read(id, received.msg_id));
    }
}

std::string Session::save(const nir::client::Received& received) {
    if (!nir::ensure_directory(settings_.recv_dir)) {
        return "(не сохранён)";
    }
    const char* prefix = received.kind == nir::client::Received::Kind::Photo ? "photo" : "file";
    const std::string path =
        settings_.recv_dir + "/" + settings_.name + "_" + prefix + "_" + std::to_string(received.msg_id) + ".bin";
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(received.data.data()), static_cast<std::streamsize>(received.data.size()));
    return out ? path : "(не сохранён)";
}

void Session::collect(nir::TimePoint now) {
    for (nir::Frame& frame : shaper_.poll_due(now)) {
        out_.push_back({nir::encode(frame)});
    }
}

bool Session::flush() {
    while (!out_.empty()) {
        nir::tls::Result r = tls_.write(out_.front().bytes);
        if (r.status == nir::tls::Status::Ok) {
            out_.pop_front();
            continue;
        }
        return r.status == nir::tls::Status::WantRead || r.status == nir::tls::Status::WantWrite;
    }
    return true;
}

}

int main(int argc, char** argv) {
    std::cout << std::unitbuf;
    if (argc != 3) {
        std::cerr << "запуск: nir_client <имя> <файл конфигурации>\n";
        return 2;
    }

    auto config = nir::Config::load(argv[2]);
    if (!config) {
        return fail(config.error());
    }
    auto shaper = nir::shaper_config_from(*config);
    if (!shaper) {
        return fail(shaper.error());
    }
    auto port = nir::net::parse_port(config->get("port", "5000"));
    if (!port) {
        return fail("неверный порт: " + config->get("port"));
    }
    auto auto_read = config->get_int("auto_read", 1);
    if (!auto_read) {
        return fail(auto_read.error());
    }

    Settings settings{argv[1], config->get("log_dir", "logs"), config->get("recv_dir", "recv"), *auto_read != 0};
    if (!nir::ensure_directory(settings.log_dir)) {
        return fail("не удалось создать каталог " + settings.log_dir);
    }
    const std::string host = config->get("host", "127.0.0.1");

    std::cout << "nir_client " << NIR_VERSION << ", " << OPENSSL_VERSION_TEXT << '\n';
    std::cout << "режим " << nir::describe(*shaper) << '\n';

    auto tls = nir::tls::Context::client(config->get("ca", "certs/server.crt"));
    if (!tls) {
        return fail(tls.error());
    }
    auto sock = nir::net::connect_tcp(host, *port);
    if (!sock) {
        return fail(sock.error());
    }
    auto conn = nir::tls::Connection::connect(*tls, std::move(*sock), host);
    if (!conn) {
        return fail(conn.error());
    }
    if (!finish_handshake(*conn)) {
        return 1;
    }
    std::cout << "подключён к " << host << ':' << *port << " как " << settings.name << " (" << conn->description()
              << ")" << std::endl;

    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    std::signal(SIGPIPE, SIG_IGN);

    Session session(settings, std::move(*conn), *shaper);
    const int rc = session.run();
    session.close();

    const nir::Metrics& m = session.metrics();
    std::cout << "итог: " << m.summary() << std::endl;
    nir::CsvLog metrics;
    if (metrics.open(settings.log_dir + "/metrics_" + settings.name + ".csv", nir::Metrics::csv_header())) {
        metrics.row({m.csv_row(settings.name, nir::mode_name(shaper->mode))});
    }
    return rc;
}
