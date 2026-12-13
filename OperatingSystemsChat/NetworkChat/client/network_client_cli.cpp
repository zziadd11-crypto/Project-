#include "network_client.hpp"
#include <csignal>
#include <iostream>
#include <mutex>
#include <string>

int main(int argc, char* argv[]) {
    std::signal(SIGPIPE, SIG_IGN);

    std::string host = "127.0.0.1";
    uint16_t port = oschat::net::DEFAULT_PORT;
    std::string username = "Student";

    if (argc >= 2) host = argv[1];
    if (argc >= 3) {
        std::string err;
        if (!oschat::net::parsePort(argv[2], port, err)) {
            std::cerr << "Error: " << err << "\n";
            return 1;
        }
    }
    if (argc >= 4) username = argv[3];

    oschat::net::NetworkClient client;
    std::mutex ioMutex;

    client.setMessageCallback([&](const oschat::net::ChatPacket& pkt) {
        std::lock_guard<std::mutex> lock(ioMutex);
        if (pkt.type == oschat::net::PacketType::SYSTEM) {
            std::cout << "[" << pkt.timestamp << "] * " << pkt.body << std::endl;
        } else {
            std::cout << "[" << pkt.timestamp << "] " << pkt.sender << ": " << pkt.body << std::endl;
        }
    });

    client.setStatusCallback([&](bool connected, const std::string& status) {
        std::lock_guard<std::mutex> lock(ioMutex);
        std::cout << "[STATUS] (" << (connected ? "ONLINE" : "OFFLINE") << ") " << status << std::endl;
    });

    client.setErrorCallback([&](const std::string& err) {
        std::lock_guard<std::mutex> lock(ioMutex);
        std::cerr << "[ERROR] " << err << std::endl;
    });

    std::string err;
    if (!client.connectToServer(host, port, username, err)) {
        std::cerr << "Connect failed: " << err << "\n";
        return 1;
    }

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line == "/quit" || line == "/exit") {
            break;
        }
        if (oschat::net::trim(line).empty()) {
            continue;
        }
        if (!client.sendMessage(line, err)) {
            std::lock_guard<std::mutex> lock(ioMutex);
            std::cerr << "[SEND ERROR] " << err << std::endl;
            if (!client.isConnected()) break;
        }
    }

    client.disconnect();
    return 0;
}
