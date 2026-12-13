#include "win_network_client.hpp"

namespace oschat::win_net {

WinNetworkClient::~WinNetworkClient() {
    disconnect();
}

void WinNetworkClient::setMessageCallback(MessageCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onMessage_ = std::move(cb);
}

void WinNetworkClient::setStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onStatus_ = std::move(cb);
}

void WinNetworkClient::setErrorCallback(ErrorCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onError_ = std::move(cb);
}

std::string WinNetworkClient::username() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return username_;
}

void WinNetworkClient::emitStatus(bool connected, const std::string& status) {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onStatus_;
    }
    if (cb) cb(connected, status);
}

void WinNetworkClient::emitError(const std::string& err) {
    ErrorCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onError_;
    }
    if (cb) cb(err);
}

bool WinNetworkClient::connectToServer(const std::string& host,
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

    if (recvThread_.joinable() && recvThread_.get_id() != std::this_thread::get_id()) {
        recvThread_.join();
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* res = nullptr;
    std::string portStr = std::to_string(port);
    int gaiErr = ::getaddrinfo(cleanHost.c_str(), portStr.c_str(), &hints, &res);
    if (gaiErr != 0 || !res) {
        errorOut = "Invalid or unresolvable server address '" + cleanHost + "'";
        return false;
    }

    SOCKET s = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == INVALID_SOCKET) {
        errorOut = "socket() failed with WSA error " + std::to_string(::WSAGetLastError());
        ::freeaddrinfo(res);
        return false;
    }

    // Non-blocking connect with 3-second timeout
    u_long nonBlocking = 1;
    ::ioctlsocket(s, FIONBIO, &nonBlocking);

    int connRes = ::connect(s, res->ai_addr, static_cast<int>(res->ai_addrlen));
    if (connRes == SOCKET_ERROR) {
        int wsaErr = ::WSAGetLastError();
        if (wsaErr != WSAEWOULDBLOCK) {
            errorOut = "Connection failed (WSA error " + std::to_string(wsaErr) + ").";
            ::closesocket(s);
            ::freeaddrinfo(res);
            return false;
        }

        fd_set writeSet{};
        FD_ZERO(&writeSet);
        FD_SET(s, &writeSet);
        timeval tv{3, 0};
        int ready = ::select(0, nullptr, &writeSet, nullptr, &tv);
        if (ready <= 0) {
            errorOut = (ready == 0)
                ? "Connection timed out (check IP, port, and Windows Firewall)."
                : "select() failed during connect.";
            ::closesocket(s);
            ::freeaddrinfo(res);
            return false;
        }

        int soErr = 0;
        int optLen = sizeof(soErr);
        if (::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &optLen) == SOCKET_ERROR || soErr != 0) {
            errorOut = "Connection refused or unreachable (WSA error " + std::to_string(soErr) + ").";
            ::closesocket(s);
            ::freeaddrinfo(res);
            return false;
        }
    }

    // Restore blocking mode
    u_long blocking = 0;
    ::ioctlsocket(s, FIONBIO, &blocking);
    ::freeaddrinfo(res);

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        sock_ = s;
        username_ = cleanUser;
    }

    disconnecting_.store(false);
    connected_.store(true);

    ChatPacket joinPkt;
    joinPkt.type = PacketType::JOIN;
    joinPkt.timestamp = currentTimestamp();
    joinPkt.sender = cleanUser;
    joinPkt.body = "joined";
    {
        std::lock_guard<std::mutex> sLock(sendMutex_);
        if (!sendFrame(s, serializePacket(joinPkt))) {
            connected_.store(false);
            ::closesocket(s);
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                sock_ = INVALID_SOCKET;
            }
            errorOut = "Connected to socket, but failed to send JOIN handshake.";
            return false;
        }
    }

    emitStatus(true, "Connected to " + cleanHost + ":" + portStr + " as " + cleanUser);
    recvThread_ = std::thread(&WinNetworkClient::receiveLoop, this);
    return true;
}

void WinNetworkClient::disconnect() {
    if (disconnecting_.exchange(true)) {
        if (recvThread_.joinable() && recvThread_.get_id() != std::this_thread::get_id()) {
            recvThread_.join();
        }
        return;
    }

    bool wasConnected = connected_.exchange(false);
    SOCKET sockToClose = INVALID_SOCKET;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        sockToClose = sock_;
        sock_ = INVALID_SOCKET;
    }

    if (sockToClose != INVALID_SOCKET) {
        if (wasConnected) {
            ChatPacket leavePkt;
            leavePkt.type = PacketType::LEAVE;
            leavePkt.timestamp = currentTimestamp();
            leavePkt.sender = username_;
            leavePkt.body = "left";
            std::lock_guard<std::mutex> sLock(sendMutex_);
            sendFrame(sockToClose, serializePacket(leavePkt));
        }
        ::shutdown(sockToClose, SD_BOTH);
        ::closesocket(sockToClose);
    }

    if (recvThread_.joinable() && recvThread_.get_id() != std::this_thread::get_id()) {
        recvThread_.join();
    }

    if (wasConnected) {
        emitStatus(false, "Disconnected");
    }
    disconnecting_.store(false);
}

bool WinNetworkClient::sendMessage(const std::string& text, std::string& errorOut) {
    if (!connected_.load()) {
        errorOut = "Not connected to any server.";
        return false;
    }

    std::string msgErr;
    if (!isValidMessage(text, msgErr)) {
        errorOut = msgErr;
        return false;
    }

    SOCKET s = INVALID_SOCKET;
    std::string user;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        s = sock_;
        user = username_;
    }

    if (s == INVALID_SOCKET) {
        errorOut = "Socket is closed.";
        return false;
    }

    ChatPacket pkt;
    pkt.type = PacketType::CHAT;
    pkt.timestamp = currentTimestamp();
    pkt.sender = user;
    pkt.body = trim(text);

    std::lock_guard<std::mutex> sLock(sendMutex_);
    if (!sendFrame(s, serializePacket(pkt))) {
        errorOut = "Failed to send message; connection may have dropped.";
        return false;
    }
    return true;
}

void WinNetworkClient::receiveLoop() {
    while (connected_.load()) {
        SOCKET s = INVALID_SOCKET;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            s = sock_;
        }
        if (s == INVALID_SOCKET) break;

        std::string raw;
        if (!recvFrame(s, raw)) break;

        ChatPacket pkt;
        if (deserializePacket(raw, pkt)) {
            MessageCallback cb;
            {
                std::lock_guard<std::mutex> lock(cbMutex_);
                cb = onMessage_;
            }
            if (cb) cb(pkt);
        }
    }

    if (connected_.exchange(false) && !disconnecting_.load()) {
        SOCKET sockToClose = INVALID_SOCKET;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            sockToClose = sock_;
            sock_ = INVALID_SOCKET;
        }
        if (sockToClose != INVALID_SOCKET) {
            ::closesocket(sockToClose);
        }
        emitError("Connection lost: server closed the connection.");
        emitStatus(false, "Disconnected (server closed)");
    }
}

} // namespace oschat::win_net
