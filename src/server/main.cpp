#include <csignal>
#include <iostream>
#include <openssl/opensslv.h>
#include <string>

#include "nir/config.hpp"
#include "nir/log.hpp"
#include "nir/net.hpp"
#include "nir/relay.hpp"
#include "nir/shaper.hpp"
#include "nir/tls.hpp"

namespace {

nir::server::Relay* g_relay = nullptr;

void on_signal(int) {
    if (g_relay != nullptr) {
        g_relay->stop();
    }
}

int fail(const std::string& message) {
    std::cerr << "nir_server: " << message << '\n';
    return 1;
}

}

int main(int argc, char** argv) {
    std::cout << std::unitbuf;
    if (argc != 2) {
        std::cerr << "запуск: nir_server <файл конфигурации>\n";
        return 2;
    }

    auto config = nir::Config::load(argv[1]);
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

    std::cout << "nir_server " << NIR_VERSION << ", " << OPENSSL_VERSION_TEXT << '\n';
    std::cout << "режим " << nir::describe(*shaper) << '\n';

    auto tls = nir::tls::Context::server(config->get("cert", "certs/server.crt"),
                                         config->get("key", "certs/server.key"));
    if (!tls) {
        return fail(tls.error());
    }

    const std::string log_dir = config->get("log_dir", "logs");
    if (!nir::ensure_directory(log_dir)) {
        return fail("не удалось создать каталог " + log_dir);
    }
    nir::server::FrameLog frames;
    if (!frames.open(log_dir + "/server.csv")) {
        return fail("не удалось открыть " + log_dir + "/server.csv");
    }

    auto listener = nir::net::listen_tcp(*port);
    if (!listener) {
        return fail(listener.error());
    }
    std::cout << "жду клиентов на порту " << *port << '\n';

    nir::server::Relay relay(std::move(*listener), std::move(*tls), *shaper, frames,
                             log_dir + "/metrics_server.csv");
    g_relay = &relay;

    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    std::signal(SIGPIPE, SIG_IGN);

    relay.run();
    g_relay = nullptr;

    std::cout << "сервер остановлен\n";
    return 0;
}
