#include "win_network_server.hpp"
#include <atomic>
#include <iostream>
#include <thread>

namespace {
std::atomic<bool> gShutdownRequested{false};

BOOL WINAPI consoleCtrlHandler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT) {
        gShutdownRequested.store(true);
        return TRUE;
    }
    return FALSE;
}
} // namespace

int main(int argc, char* argv[]) {
    oschat::win_net::WsaSession wsa;
    if (!wsa.ok()) {
        std::cerr << "WSAStartup failed.\n";
        return 1;
    }

    uint16_t port = oschat::win_net::DEFAULT_PORT;
    if (argc >= 2) {
        std::string err;
        if (!oschat::win_net::parsePort(argv[1], port, err)) {
            std::cerr << "Error: " << err << "\n";
            return 1;
        }
    }

    ::SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);

    oschat::win_net::WinNetworkServer server(port);
    server.setLogCallback([](const std::string& line) {
        std::cout << line << std::endl;
    });

    std::string error;
    if (!server.start(error)) {
        std::cerr << "Failed to start server: " << error << "\n";
        return 1;
    }

    std::cout << "====================================================\n";
    std::cout << "  OS Project - Windows Winsock2 TCP Chat Server\n";
    std::cout << "  Port       : " << server.boundPort() << "\n";
    std::cout << "  Localhost  : 127.0.0.1\n";
    auto lanIps = oschat::win_net::getLocalLanAddresses();
    if (lanIps.empty()) {
        std::cout << "  LAN IPs    : (run 'ipconfig' in CMD to view IPv4 address)\n";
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
