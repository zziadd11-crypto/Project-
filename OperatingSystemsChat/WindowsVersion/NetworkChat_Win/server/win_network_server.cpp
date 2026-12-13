#include "win_network_server.hpp"

namespace oschat::win_net {

WinNetworkServer::WinNetworkServer(uint16_t port) : requestedPort_(port) {}

WinNetworkServer::~WinNetworkServer() {
    stop();
}

void WinNetworkServer::setLogCallback(LogCallback cb) {
    std::lock_guard<std::mutex> lock(logMutex_);
    logCb_ = std::move(cb);
}

void WinNetworkServer::log(const std::string& msg) {
    std::lock_guard<std::mutex> lock(logMutex_);
    if (logCb_) {
        logCb_("[" + currentTimestamp() + "] " + msg);
    }
}

size_t WinNetworkServer::connectedClientCount() const {
    std::lock_guard<std::mutex> lock(clientsMutex_);
    size_t count = 0;
    for (const auto& c : clients_) {
        if (c->active.load()) ++count;
    }
    return count;
}

bool WinNetworkServer::start(std::string& errorOut) {
    if (running_.load()) {
        errorOut = "Server is already running.";
        return false;
    }

    listenSock_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock_ == INVALID_SOCKET) {
        errorOut = "socket() failed with WSA error " + std::to_string(::WSAGetLastError());
        return false;
    }

    BOOL opt = TRUE;
    ::setsockopt(listenSock_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(requestedPort_);

    if (::bind(listenSock_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        errorOut = "bind() failed on port " + std::to_string(requestedPort_) +
                   " with WSA error " + std::to_string(::WSAGetLastError());
        ::closesocket(listenSock_);
        listenSock_ = INVALID_SOCKET;
        return false;
    }

    sockaddr_in actualAddr{};
    int actualLen = sizeof(actualAddr);
    if (::getsockname(listenSock_, reinterpret_cast<sockaddr*>(&actualAddr), &actualLen) == 0) {
        boundPort_.store(ntohs(actualAddr.sin_port));
    } else {
        boundPort_.store(requestedPort_);
    }

    if (::listen(listenSock_, 32) == SOCKET_ERROR) {
        errorOut = "listen() failed with WSA error " + std::to_string(::WSAGetLastError());
        ::closesocket(listenSock_);
        listenSock_ = INVALID_SOCKET;
        return false;
    }

    running_.store(true);
    acceptThread_ = std::thread(&WinNetworkServer::acceptLoop, this);
    log("Winsock2 TCP Chat Server listening on 0.0.0.0:" + std::to_string(boundPort_.load()));
    return true;
}

void WinNetworkServer::stop() {
    if (!running_.exchange(false)) {
        if (listenSock_ != INVALID_SOCKET) {
            ::closesocket(listenSock_);
            listenSock_ = INVALID_SOCKET;
        }
        return;
    }

    if (listenSock_ != INVALID_SOCKET) {
        ::shutdown(listenSock_, SD_BOTH);
        ::closesocket(listenSock_);
        listenSock_ = INVALID_SOCKET;
    }

    if (acceptThread_.joinable()) {
        acceptThread_.join();
    }

    std::vector<std::shared_ptr<ClientSession>> snapshot;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        snapshot = std::move(clients_);
        clients_.clear();
    }

    for (auto& session : snapshot) {
        session->active.store(false);
        if (session->sock != INVALID_SOCKET) {
            ::shutdown(session->sock, SD_BOTH);
            ::closesocket(session->sock);
            session->sock = INVALID_SOCKET;
        }
        session->sendCv.notify_all();
    }

    for (auto& session : snapshot) {
        if (session->readerThread.joinable()) session->readerThread.join();
        if (session->writerThread.joinable()) session->writerThread.join();
    }

    log("Winsock2 TCP Chat Server stopped cleanly.");
}

void WinNetworkServer::acceptLoop() {
    while (running_.load()) {
        fd_set readSet{};
        FD_ZERO(&readSet);
        FD_SET(listenSock_, &readSet);
        timeval tv{0, 200000}; // 200ms poll timeout for clean shutdown

        int ready = ::select(0, &readSet, nullptr, nullptr, &tv);
        if (ready == SOCKET_ERROR) break;
        if (ready == 0) continue;

        sockaddr_in clientAddr{};
        int addrLen = sizeof(clientAddr);
        SOCKET clientSock = ::accept(listenSock_, reinterpret_cast<sockaddr*>(&clientAddr), &addrLen);
        if (clientSock == INVALID_SOCKET) {
            if (!running_.load()) break;
            continue;
        }

        // On Windows, SO_SNDTIMEO takes a DWORD in milliseconds
        DWORD sndTimeoutMs = 2000;
        ::setsockopt(clientSock, SOL_SOCKET, SO_SNDTIMEO,
                     reinterpret_cast<const char*>(&sndTimeoutMs), sizeof(sndTimeoutMs));

        char ipBuf[INET_ADDRSTRLEN]{};
        ::inet_ntop(AF_INET, &clientAddr.sin_addr, ipBuf, sizeof(ipBuf));
        std::string endpoint = std::string(ipBuf) + ":" + std::to_string(ntohs(clientAddr.sin_port));

        auto session = std::make_shared<ClientSession>();
        session->id = nextClientId_.fetch_add(1);
        session->sock = clientSock;
        session->endpoint = endpoint;
        session->username = "Client-" + std::to_string(session->id);

        {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            clients_.push_back(session);
        }

        log("Incoming connection #" + std::to_string(session->id) + " from " + endpoint);
        session->writerThread = std::thread(&WinNetworkServer::handleClientWriter, this, session);
        session->readerThread = std::thread(&WinNetworkServer::handleClientReader, this, session);
    }
}

void WinNetworkServer::handleClientReader(std::shared_ptr<ClientSession> session) {
    bool joinedAnnounced = false;

    while (running_.load() && session->active.load()) {
        std::string raw;
        if (!recvFrame(session->sock, raw)) break;

        ChatPacket pkt;
        if (!deserializePacket(raw, pkt)) continue;

        if (pkt.type == PacketType::JOIN) {
            std::string cleanName = sanitizeField(pkt.sender, MAX_USERNAME_LEN);
            if (!cleanName.empty()) session->username = cleanName;
            if (!joinedAnnounced) {
                joinedAnnounced = true;
                log("User '" + session->username + "' joined from " + session->endpoint);
                ChatPacket sysPkt;
                sysPkt.type = PacketType::SYSTEM;
                sysPkt.timestamp = currentTimestamp();
                sysPkt.sender = "Server";
                sysPkt.body = session->username + " joined the chat.";
                enqueueBroadcast(sysPkt);
            }
        } else if (pkt.type == PacketType::CHAT) {
            std::string cleanBody = sanitizeField(pkt.body, MAX_MESSAGE_LEN);
            if (cleanBody.empty()) continue;
            ChatPacket outPkt;
            outPkt.type = PacketType::CHAT;
            outPkt.timestamp = currentTimestamp();
            outPkt.sender = session->username;
            outPkt.body = cleanBody;
            log("[" + outPkt.sender + "]: " + outPkt.body);
            enqueueBroadcast(outPkt);
        } else if (pkt.type == PacketType::LEAVE) {
            break;
        }
    }

    removeClient(session->id, joinedAnnounced);
}

void WinNetworkServer::handleClientWriter(std::shared_ptr<ClientSession> session) {
    while (running_.load() && session->active.load()) {
        std::string nextFrame;
        {
            std::unique_lock<std::mutex> lock(session->sendMutex);
            session->sendCv.wait(lock, [&]() {
                return !running_.load() || !session->active.load() || !session->sendQueue.empty();
            });
            if (!running_.load() || !session->active.load()) break;
            nextFrame = std::move(session->sendQueue.front());
            session->sendQueue.pop();
        }

        if (!sendFrame(session->sock, nextFrame)) {
            session->active.store(false);
            if (session->sock != INVALID_SOCKET) {
                ::shutdown(session->sock, SD_BOTH);
            }
            break;
        }
    }
}

void WinNetworkServer::enqueueBroadcast(const ChatPacket& pkt) {
    std::string serialized = serializePacket(pkt);
    std::lock_guard<std::mutex> lock(clientsMutex_);
    for (auto& session : clients_) {
        if (!session->active.load()) continue;
        {
            std::lock_guard<std::mutex> qLock(session->sendMutex);
            if (session->sendQueue.size() < 256) {
                session->sendQueue.push(serialized);
            }
        }
        session->sendCv.notify_one();
    }
}

void WinNetworkServer::removeClient(int clientId, bool notifyLeave) {
    std::shared_ptr<ClientSession> removed;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        for (auto it = clients_.begin(); it != clients_.end(); ++it) {
            if ((*it)->id == clientId) {
                removed = *it;
                clients_.erase(it);
                break;
            }
        }
    }

    if (!removed) return;

    removed->active.store(false);
    if (removed->sock != INVALID_SOCKET) {
        ::shutdown(removed->sock, SD_BOTH);
        ::closesocket(removed->sock);
        removed->sock = INVALID_SOCKET;
    }
    removed->sendCv.notify_all();

    if (removed->writerThread.joinable() &&
        removed->writerThread.get_id() != std::this_thread::get_id()) {
        removed->writerThread.join();
    }
    if (removed->readerThread.joinable() &&
        removed->readerThread.get_id() == std::this_thread::get_id()) {
        removed->readerThread.detach();
    }

    log("Disconnected #" + std::to_string(clientId) + " (" + removed->username + ")");
    if (notifyLeave && running_.load()) {
        ChatPacket sysPkt;
        sysPkt.type = PacketType::SYSTEM;
        sysPkt.timestamp = currentTimestamp();
        sysPkt.sender = "Server";
        sysPkt.body = removed->username + " left the chat.";
        enqueueBroadcast(sysPkt);
    }
}

} // namespace oschat::win_net
