#pragma once

#include "../common/protocol.hpp"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace oschat::net {

class NetworkClient {
public:
    using MessageCallback = std::function<void(const ChatPacket&)>;
    using StatusCallback = std::function<void(bool connected, const std::string& statusText)>;
    using ErrorCallback = std::function<void(const std::string& errorMsg)>;

    NetworkClient() = default;
    ~NetworkClient();

    NetworkClient(const NetworkClient&) = delete;
    NetworkClient& operator=(const NetworkClient&) = delete;

    void setMessageCallback(MessageCallback cb);
    void setStatusCallback(StatusCallback cb);
    void setErrorCallback(ErrorCallback cb);

    bool connectToServer(const std::string& host,
                         uint16_t port,
                         const std::string& username,
                         std::string& errorOut);
    void disconnect();
    bool sendMessage(const std::string& text, std::string& errorOut);

    bool isConnected() const { return connected_.load(); }
    std::string username() const;

private:
    void receiveLoop();
    void emitStatus(bool connected, const std::string& status);
    void emitError(const std::string& err);

    std::atomic<bool> connected_{false};
    std::atomic<bool> disconnecting_{false};
    int sockFd_{-1};
    std::string username_;
    std::string serverEndpoint_;

    mutable std::mutex stateMutex_;
    std::mutex sendMutex_;
    std::thread recvThread_;

    std::mutex cbMutex_;
    MessageCallback onMessage_;
    StatusCallback onStatus_;
    ErrorCallback onError_;
};

} // namespace oschat::net
