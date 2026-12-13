#include "network_client.hpp"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace oschat::net {

NetworkClient::~NetworkClient() {
    disconnect();
}

void NetworkClient::setMessageCallback(MessageCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onMessage_ = std::move(cb);
}

void NetworkClient::setStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onStatus_ = std::move(cb);
}

void NetworkClient::setErrorCallback(ErrorCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onError_ = std::move(cb);
}

std::string NetworkClient::username() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return username_;
}

void NetworkClient::emitStatus(bool connected, const std::string& status) {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onStatus_;
    }
    if (cb) {
        cb(connected, status);
    }
}

void NetworkClient::emitError(const std::string& err) {
    ErrorCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onError_;
    }
    if (cb) {
        cb(err);
    }
}

bool NetworkClient::connectToServer(const std::string& host,
                                    uint16_t port,
                                    const std::string& username,
                                    std::string& errorOut) {
    if (connected_.load()) {
        errorOut = "Already connected. Disconnect first.";
        return false;
    }

    std::string cleanHost = trim(host);
    if (cleanHost.empty()) {
        errorOut = "Server IP address cannot be empty.";
        return false;
    }

    std::string userErr;
    if (!isValidUsername(username, userErr)) {
        errorOut = userErr;
        return false;
    }
    std::string cleanUser = trim(username);

    // Ensure any previous receiver thread is joined before reconnecting
    if (recvThread_.joinable() && recvThread_.get_id() != std::this_thread::get_id()) {
        recvThread_.join();
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* res = nullptr;
    std::string portStr = std::to_string(port);
    int gaiErr = ::getaddrinfo(cleanHost.c_str(), portStr.c_str(), &hints, &res);
    if (gaiErr != 0 || !res) {
        errorOut = std::string("Invalid or unresolvable server address '") + cleanHost + "': " + ::gai_strerror(gaiErr);
        return false;
    }

    int fd = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        errorOut = std::string("socket() failed: ") + std::strerror(errno);
        ::freeaddrinfo(res);
        return false;
    }

    // Non-blocking connect with 3-second timeout so invalid/unreachable hosts do not freeze caller
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }

    int connRes = ::connect(fd, res->ai_addr, res->ai_addrlen);
    if (connRes < 0 && errno != EINPROGRESS) {
        errorOut = std::string("Connection failed: ") + std::strerror(errno);
        ::close(fd);
        ::freeaddrinfo(res);
        return false;
    }

    if (connRes != 0) {
        pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLOUT;
        int ready = ::poll(&pfd, 1, 3000);
        if (ready <= 0) {
            errorOut = (ready == 0)
                ? "Connection timed out (check IP, port, and firewall)."
                : std::string("poll() failed: ") + std::strerror(errno);
            ::close(fd);
            ::freeaddrinfo(res);
            return false;
        }
        int soErr = 0;
        socklen_t len = sizeof(soErr);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &len) < 0 || soErr != 0) {
            errorOut = std::string("Connection refused or unreachable: ") +
                       std::strerror(soErr != 0 ? soErr : errno);
            ::close(fd);
            ::freeaddrinfo(res);
            return false;
        }
    }

    // Restore blocking mode for clean recvExact/sendAll behavior
    if (flags >= 0) {
        ::fcntl(fd, F_SETFL, flags);
    }
    ::freeaddrinfo(res);

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        sockFd_ = fd;
        username_ = cleanUser;
        serverEndpoint_ = cleanHost + ":" + portStr;
    }

    disconnecting_.store(false);
    connected_.store(true);

    // Send JOIN packet identifying this client
    ChatPacket joinPkt;
    joinPkt.type = PacketType::JOIN;
    joinPkt.timestamp = currentTimestamp();
    joinPkt.sender = cleanUser;
    joinPkt.body = "joined";
    {
        std::lock_guard<std::mutex> sLock(sendMutex_);
        if (!sendFrame(fd, serializePacket(joinPkt))) {
            connected_.store(false);
            ::close(fd);
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                sockFd_ = -1;
            }
            errorOut = "Connected to socket, but failed to send JOIN handshake.";
            return false;
        }
    }

    emitStatus(true, "Connected to " + cleanHost + ":" + portStr + " as " + cleanUser);
    recvThread_ = std::thread(&NetworkClient::receiveLoop, this);
    return true;
}

void NetworkClient::disconnect() {
    if (disconnecting_.exchange(true)) {
        if (recvThread_.joinable() && recvThread_.get_id() != std::this_thread::get_id()) {
            recvThread_.join();
        }
        return;
    }

    bool wasConnected = connected_.exchange(false);
    int fdToClose = -1;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        fdToClose = sockFd_;
        sockFd_ = -1;
    }

    if (fdToClose >= 0) {
        if (wasConnected) {
            ChatPacket leavePkt;
            leavePkt.type = PacketType::LEAVE;
            leavePkt.timestamp = currentTimestamp();
            leavePkt.sender = username_;
            leavePkt.body = "left";
            std::lock_guard<std::mutex> sLock(sendMutex_);
            sendFrame(fdToClose, serializePacket(leavePkt));
        }
        ::shutdown(fdToClose, SHUT_RDWR);
        ::close(fdToClose);
    }

    if (recvThread_.joinable() && recvThread_.get_id() != std::this_thread::get_id()) {
        recvThread_.join();
    }

    if (wasConnected) {
        emitStatus(false, "Disconnected");
    }
    disconnecting_.store(false);
}

bool NetworkClient::sendMessage(const std::string& text, std::string& errorOut) {
    if (!connected_.load()) {
        errorOut = "Not connected to any server.";
        return false;
    }

    std::string msgErr;
    if (!isValidMessage(text, msgErr)) {
        errorOut = msgErr;
        return false;
    }

    int fd = -1;
    std::string user;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        fd = sockFd_;
        user = username_;
    }

    if (fd < 0) {
        errorOut = "Socket is closed.";
        return false;
    }

    ChatPacket pkt;
    pkt.type = PacketType::CHAT;
    pkt.timestamp = currentTimestamp();
    pkt.sender = user;
    pkt.body = trim(text);

    std::lock_guard<std::mutex> sLock(sendMutex_);
    if (!sendFrame(fd, serializePacket(pkt))) {
        errorOut = "Failed to send message; connection may have dropped.";
        return false;
    }
    return true;
}

void NetworkClient::receiveLoop() {
    while (connected_.load()) {
        int fd = -1;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            fd = sockFd_;
        }
        if (fd < 0) {
            break;
        }

        std::string raw;
        if (!recvFrame(fd, raw)) {
            break;
        }

        ChatPacket pkt;
        if (deserializePacket(raw, pkt)) {
            MessageCallback cb;
            {
                std::lock_guard<std::mutex> lock(cbMutex_);
                cb = onMessage_;
            }
            if (cb) {
                cb(pkt);
            }
        }
    }

    if (connected_.exchange(false) && !disconnecting_.load()) {
        int fdToClose = -1;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            fdToClose = sockFd_;
            sockFd_ = -1;
        }
        if (fdToClose >= 0) {
            ::close(fdToClose);
        }
        emitError("Connection lost: server closed the connection.");
        emitStatus(false, "Disconnected (server closed)");
    }
}

} // namespace oschat::net
