#include "network_server.hpp"
#include <atomic>
#include <csignal>
#include <iostream>
#include <thread>

namespace {
std::atomic<bool> gShutdownRequested{false};

void handleSignal(int) {
    gShutdownRequested.store(true);
}
} // namespace

int main(int argc, char* argv[]) {
    uint16_t port = oschat::net::DEFAULT_PORT;
    if (argc >= 2) {
        std::string err;
        if (!oschat::net::parsePort(argv[1], port, err)) {
            std::cerr << "Error: " << err << "\n";
            std::cerr << "Usage: " << argv[0] << " [port]\n";
            return 1;
        }
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);
    std::signal(SIGPIPE, SIG_IGN);

    oschat::net::NetworkServer server(port);
    server.setLogCallback([](const std::string& line) {
        std::cout << line << std::endl;
    });

    std::string error;
    if (!server.start(error)) {
        std::cerr << "Failed to start server: " << error << "\n";
        return 1;
    }

    std::cout << "====================================================\n";
    std::cout << "  OS Project - Network Chat TCP Server\n";
    std::cout << "  Port       : " << server.boundPort() << "\n";
    std::cout << "  Localhost  : 127.0.0.1\n";
    auto lanIps = oschat::net::getLocalLanAddresses();
    if (lanIps.empty()) {
        std::cout << "  LAN IPs    : (none detected; use 'ip addr' / 'hostname -I')\n";
    } else {
        for (const auto& ip : lanIps) {
            std::cout << "  LAN IP     : " << ip << "\n";
        }
    }
    std::cout << "  Press Ctrl+C to stop the server safely.\n";
    std::cout << "====================================================\n";

    while (!gShutdownRequested.load() && server.isRunning()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "\nShutting down server...\n";
    server.stop();
    return 0;
}
