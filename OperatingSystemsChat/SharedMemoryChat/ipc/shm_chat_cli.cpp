#include "shm_chat_manager.hpp"
#include <csignal>
#include <iostream>
#include <mutex>
#include <string>

int main(int argc, char* argv[]) {
    std::string username = "Process-" + std::to_string(::getpid());
    std::string shmName = oschat::shm::DEFAULT_SHM_NAME;

    if (argc >= 2) username = argv[1];
    if (argc >= 3) shmName = argv[2];

    oschat::shm::ShmChatManager manager;
    std::mutex ioMutex;

    manager.setMessageCallback([&](const oschat::shm::ChatEvent& ev) {
        std::lock_guard<std::mutex> lock(ioMutex);
        if (ev.isSystem) {
            std::cout << "[" << ev.timestamp << "] * " << ev.text << std::endl;
        } else {
            std::cout << "[" << ev.timestamp << "] " << ev.sender << " (PID " << ev.senderPid << "): " << ev.text << std::endl;
        }
    });

    manager.setStatusCallback([&](bool joined, const std::string& status) {
        std::lock_guard<std::mutex> lock(ioMutex);
        std::cout << "[STATUS] (" << (joined ? "ATTACHED" : "DETACHED") << ") " << status << std::endl;
    });

    manager.setErrorCallback([&](const std::string& err) {
        std::lock_guard<std::mutex> lock(ioMutex);
        std::cerr << "[ERROR] " << err << std::endl;
    });

    std::string err;
    if (!manager.join(shmName, username, err)) {
        std::cerr << "Join failed: " << err << "\n";
        return 1;
    }

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line == "/quit" || line == "/exit") {
            break;
        }
        if (oschat::shm::trim(line).empty()) {
            continue;
        }
        if (!manager.sendMessage(line, err)) {
            std::lock_guard<std::mutex> lock(ioMutex);
            std::cerr << "[SEND ERROR] " << err << std::endl;
        }
    }

    manager.leave();
    return 0;
}
