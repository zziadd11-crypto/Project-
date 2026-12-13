#pragma once

#include "../common/win_protocol.hpp"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace oschat::win_net {

class WinNetworkServer {
public:
    using LogCallback = std::function<void(const std::string&)>;

    explicit WinNetworkServer(uint16_t port = DEFAULT_PORT);
    ~WinNetworkServer();

    WinNetworkServer(const WinNetworkServer&) = delete;
    WinNetworkServer& operator=(const WinNetworkServer&) = delete;

    void setLogCallback(LogCallback cb);
    bool start(std::string& errorOut);
    void stop();

    bool isRunning() const { return running_.load(); }
    uint16_t boundPort() const { return boundPort_.load(); }
    size_t connectedClientCount() const;

private:
    struct ClientSession {
        int id{0};
        SOCKET sock{INVALID_SOCKET};
        std::string username;
        std::string endpoint;
        std::atomic<bool> active{true};

        std::mutex sendMutex;
        std::condition_variable sendCv;
        std::queue<std::string> sendQueue;

        std::thread readerThread;
        std::thread writerThread;
    };

    void acceptLoop();
    void handleClientReader(std::shared_ptr<ClientSession> session);
    void handleClientWriter(std::shared_ptr<ClientSession> session);
    void enqueueBroadcast(const ChatPacket& pkt);
    void removeClient(int clientId, bool notifyLeave);
    void log(const std::string& msg);

    uint16_t requestedPort_;
    std::atomic<uint16_t> boundPort_{0};
    SOCKET listenSock_{INVALID_SOCKET};
    std::atomic<bool> running_{false};
    std::atomic<int> nextClientId_{1};

    std::thread acceptThread_;
    mutable std::mutex clientsMutex_;
    std::vector<std::shared_ptr<ClientSession>> clients_;

    std::mutex logMutex_;
    LogCallback logCb_;
};

} // namespace oschat::win_net
