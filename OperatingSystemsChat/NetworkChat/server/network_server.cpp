#include "network_server.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace oschat::net {

NetworkServer::NetworkServer(uint16_t port) : requestedPort_(port) {}

NetworkServer::~NetworkServer() {
    stop();
}

void NetworkServer::setLogCallback(LogCallback cb) {
    std::lock_guard<std::mutex> lock(logMutex_);
    logCb_ = std::move(cb);
}

void NetworkServer::log(const std::string& msg) {
    std::lock_guard<std::mutex> lock(logMutex_);
    if (logCb_) {
        logCb_("[" + currentTimestamp() + "] " + msg);
    }
}

size_t NetworkServer::connectedClientCount() const {
    std::lock_guard<std::mutex> lock(clientsMutex_);
    size_t count = 0;
    for (const auto& c : clients_) {
        if (c->active.load()) {
            ++count;
        }
    }
    return count;
}

bool NetworkServer::start(std::string& errorOut) {
    if (running_.load()) {
        errorOut = "Server is already running.";
        return false;
    }

    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) {
        errorOut = std::string("socket() failed: ") + std::strerror(errno);
        return false;
    }

    int opt = 1;
    if (::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        errorOut = std::string("setsockopt(SO_REUSEADDR) failed: ") + std::strerror(errno);
        ::close(listenFd_);
        listenFd_ = -1;
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY); // Listen on localhost (127.0.0.1) and all LAN interfaces
    addr.sin_port = htons(requestedPort_);

    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        errorOut = std::string("bind() failed on port ") + std::to_string(requestedPort_) + ": " + std::strerror(errno);
        ::close(listenFd_);
        listenFd_ = -1;
        return false;
    }

    sockaddr_in actualAddr{};
    socklen_t actualLen = sizeof(actualAddr);
    if (::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&actualAddr), &actualLen) == 0) {
        boundPort_.store(ntohs(actualAddr.sin_port));
    } else {
        boundPort_.store(requestedPort_);
    }

    if (::listen(listenFd_, 32) < 0) {
        errorOut = std::string("listen() failed: ") + std::strerror(errno);
        ::close(listenFd_);
        listenFd_ = -1;
        return false;
    }

    running_.store(true);
    acceptThread_ = std::thread(&NetworkServer::acceptLoop, this);
    log("TCP Chat Server listening on 0.0.0.0:" + std::to_string(boundPort_.load()));
    return true;
}

void NetworkServer::stop() {
    if (!running_.exchange(false)) {
        if (listenFd_ >= 0) {
            ::close(listenFd_);
            listenFd_ = -1;
        }
        return;
    }

    if (listenFd_ >= 0) {
        ::shutdown(listenFd_, SHUT_RDWR);
        ::close(listenFd_);
        listenFd_ = -1;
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
        if (session->sockFd >= 0) {
            ::shutdown(session->sockFd, SHUT_RDWR);
            ::close(session->sockFd);
            session->sockFd = -1;
        }
        session->sendCv.notify_all();
    }

    for (auto& session : snapshot) {
        if (session->readerThread.joinable()) {
            session->readerThread.join();
        }
        if (session->writerThread.joinable()) {
            session->writerThread.join();
        }
    }

    log("TCP Chat Server stopped cleanly.");
}

void NetworkServer::acceptLoop() {
    while (running_.load()) {
        pollfd pfd{};
        pfd.fd = listenFd_;
        pfd.events = POLLIN;
        int ready = ::poll(&pfd, 1, 200);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (ready == 0) {
            continue;
        }

        sockaddr_in clientAddr{};
        socklen_t addrLen = sizeof(clientAddr);
        int clientFd = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&clientAddr), &addrLen);
        if (clientFd < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            if (!running_.load()) break;
            log(std::string("accept() warning: ") + std::strerror(errno));
            continue;
        }

        // Prevent slow or dead clients from hanging send() indefinitely
        timeval sndTimeout{};
        sndTimeout.tv_sec = 2;
        sndTimeout.tv_usec = 0;
        ::setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &sndTimeout, sizeof(sndTimeout));

        char ipBuf[INET_ADDRSTRLEN]{};
        ::inet_ntop(AF_INET, &clientAddr.sin_addr, ipBuf, sizeof(ipBuf));
        std::string endpoint = std::string(ipBuf) + ":" + std::to_string(ntohs(clientAddr.sin_port));

        auto session = std::make_shared<ClientSession>();
        session->id = nextClientId_.fetch_add(1);
        session->sockFd = clientFd;
        session->endpoint = endpoint;
        session->username = "Client-" + std::to_string(session->id);

        {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            clients_.push_back(session);
        }

        log("Incoming connection #" + std::to_string(session->id) + " from " + endpoint);
        session->writerThread = std::thread(&NetworkServer::handleClientWriter, this, session);
        session->readerThread = std::thread(&NetworkServer::handleClientReader, this, session);
    }
}

void NetworkServer::handleClientReader(std::shared_ptr<ClientSession> session) {
    bool joinedAnnounced = false;

    while (running_.load() && session->active.load()) {
        std::string raw;
        if (!recvFrame(session->sockFd, raw)) {
            break;
        }

        ChatPacket pkt;
        if (!deserializePacket(raw, pkt)) {
            continue;
        }

        if (pkt.type == PacketType::JOIN) {
            std::string cleanName = sanitizeField(pkt.sender, MAX_USERNAME_LEN);
            if (!cleanName.empty()) {
                session->username = cleanName;
            }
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
            if (cleanBody.empty()) {
                continue;
            }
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

void NetworkServer::handleClientWriter(std::shared_ptr<ClientSession> session) {
    while (running_.load() && session->active.load()) {
        std::string nextFrame;
        {
            std::unique_lock<std::mutex> lock(session->sendMutex);
            session->sendCv.wait(lock, [&]() {
                return !running_.load() || !session->active.load() || !session->sendQueue.empty();
            });
            if (!running_.load() || !session->active.load()) {
                break;
            }
            nextFrame = std::move(session->sendQueue.front());
            session->sendQueue.pop();
        }

        if (!sendFrame(session->sockFd, nextFrame)) {
            // Failed write or slow client timeout -> close this socket without blocking others
            session->active.store(false);
            if (session->sockFd >= 0) {
                ::shutdown(session->sockFd, SHUT_RDWR);
            }
            break;
        }
    }
}

void NetworkServer::enqueueBroadcast(const ChatPacket& pkt) {
    std::string serialized = serializePacket(pkt);
    std::lock_guard<std::mutex> lock(clientsMutex_);
    for (auto& session : clients_) {
        if (!session->active.load()) {
            continue;
        }
        {
            std::lock_guard<std::mutex> qLock(session->sendMutex);
            // Cap per-client queue to avoid unbounded memory growth on severely stalled peers
            if (session->sendQueue.size() < 256) {
                session->sendQueue.push(serialized);
            }
        }
        session->sendCv.notify_one();
    }
}

void NetworkServer::removeClient(int clientId, bool notifyLeave) {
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

    if (!removed) {
        return;
    }

    removed->active.store(false);
    if (removed->sockFd >= 0) {
        ::shutdown(removed->sockFd, SHUT_RDWR);
        ::close(removed->sockFd);
        removed->sockFd = -1;
    }
    removed->sendCv.notify_all();

    // Only join writerThread here (readerThread is calling removeClient on itself, so detach it)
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

} // namespace oschat::net
