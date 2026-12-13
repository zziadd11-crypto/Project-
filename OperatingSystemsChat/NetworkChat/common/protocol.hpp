#pragma once

#include <arpa/inet.h>
#include <cerrno>
#include <cstdint>
#include <ctime>
#include <cstring>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace oschat::net {

constexpr uint16_t DEFAULT_PORT = 5555;
constexpr uint32_t MAX_FRAME_SIZE = 4096;
constexpr size_t MAX_USERNAME_LEN = 32;
constexpr size_t MAX_MESSAGE_LEN = 1024;

enum class PacketType : uint8_t {
    JOIN = 1,
    CHAT = 2,
    LEAVE = 3,
    SYSTEM = 4
};

struct ChatPacket {
    PacketType type{PacketType::CHAT};
    std::string timestamp;
    std::string sender;
    std::string body;
};

inline std::string currentTimestamp() {
    std::time_t now = std::time(nullptr);
    std::tm tmBuf{};
    localtime_r(&now, &tmBuf);
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
    return std::string(buf);
}

inline std::string trim(const std::string& input) {
    size_t start = input.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return "";
    }
    size_t end = input.find_last_not_of(" \t\r\n");
    return input.substr(start, end - start + 1);
}

inline std::string sanitizeField(const std::string& input, size_t maxLen) {
    std::string out;
    out.reserve(std::min(input.size(), maxLen));
    for (unsigned char ch : input) {
        if (out.size() >= maxLen) {
            break;
        }
        if (ch == '|' || ch == '\n' || ch == '\r' || ch == '\0') {
            out.push_back(' ');
        } else if (ch >= 32 || ch == '\t') {
            out.push_back(static_cast<char>(ch));
        }
    }
    return trim(out);
}

inline bool isValidUsername(const std::string& username, std::string& errorOut) {
    std::string clean = trim(username);
    if (clean.empty()) {
        errorOut = "Username cannot be empty.";
        return false;
    }
    if (clean.size() > MAX_USERNAME_LEN) {
        errorOut = "Username cannot exceed 32 characters.";
        return false;
    }
    if (clean.find('|') != std::string::npos) {
        errorOut = "Username cannot contain the '|' character.";
        return false;
    }
    return true;
}

inline bool parsePort(const std::string& portStr, uint16_t& portOut, std::string& errorOut) {
    std::string clean = trim(portStr);
    if (clean.empty()) {
        errorOut = "Port number cannot be empty.";
        return false;
    }
    for (unsigned char c : clean) {
        if (c < '0' || c > '9') {
            errorOut = "Port must be a numeric value between 1024 and 65535.";
            return false;
        }
    }
    try {
        long val = std::stol(clean);
        if (val < 1 || val > 65535) {
            errorOut = "Port must be between 1 and 65535.";
            return false;
        }
        portOut = static_cast<uint16_t>(val);
        return true;
    } catch (...) {
        errorOut = "Invalid port number.";
        return false;
    }
}

inline bool isValidMessage(const std::string& msg, std::string& errorOut) {
    std::string clean = trim(msg);
    if (clean.empty()) {
        errorOut = "Cannot send an empty message.";
        return false;
    }
    if (clean.size() > MAX_MESSAGE_LEN) {
        errorOut = "Message exceeds maximum length of 1024 characters.";
        return false;
    }
    return true;
}

inline std::string serializePacket(const ChatPacket& pkt) {
    std::string ts = pkt.timestamp.empty() ? currentTimestamp() : sanitizeField(pkt.timestamp, 16);
    std::string sender = sanitizeField(pkt.sender, MAX_USERNAME_LEN);
    std::string body = sanitizeField(pkt.body, MAX_MESSAGE_LEN);
    std::ostringstream oss;
    oss << static_cast<int>(pkt.type) << "|" << ts << "|" << sender << "|" << body;
    return oss.str();
}

inline bool deserializePacket(const std::string& raw, ChatPacket& out) {
    size_t p1 = raw.find('|');
    if (p1 == std::string::npos) return false;
    size_t p2 = raw.find('|', p1 + 1);
    if (p2 == std::string::npos) return false;
    size_t p3 = raw.find('|', p2 + 1);
    if (p3 == std::string::npos) return false;

    try {
        int typeInt = std::stoi(raw.substr(0, p1));
        if (typeInt < 1 || typeInt > 4) return false;
        out.type = static_cast<PacketType>(typeInt);
    } catch (...) {
        return false;
    }
    out.timestamp = raw.substr(p1 + 1, p2 - p1 - 1);
    out.sender = raw.substr(p2 + 1, p3 - p2 - 1);
    out.body = raw.substr(p3 + 1);
    return true;
}

inline bool sendAll(int sockFd, const void* data, size_t length) {
    const uint8_t* ptr = static_cast<const uint8_t*>(data);
    size_t remaining = length;
    while (remaining > 0) {
        ssize_t sent = ::send(sockFd, ptr, remaining, MSG_NOSIGNAL);
        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (sent == 0) {
            return false;
        }
        ptr += sent;
        remaining -= static_cast<size_t>(sent);
    }
    return true;
}

inline bool recvExact(int sockFd, void* data, size_t length) {
    uint8_t* ptr = static_cast<uint8_t*>(data);
    size_t remaining = length;
    while (remaining > 0) {
        ssize_t recvd = ::recv(sockFd, ptr, remaining, 0);
        if (recvd < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (recvd == 0) {
            return false; // Peer closed connection cleanly
        }
        ptr += recvd;
        remaining -= static_cast<size_t>(recvd);
    }
    return true;
}

inline bool sendFrame(int sockFd, const std::string& payload) {
    if (payload.size() > MAX_FRAME_SIZE) {
        return false;
    }
    uint32_t netLen = htonl(static_cast<uint32_t>(payload.size()));
    if (!sendAll(sockFd, &netLen, sizeof(netLen))) {
        return false;
    }
    if (!payload.empty() && !sendAll(sockFd, payload.data(), payload.size())) {
        return false;
    }
    return true;
}

inline bool recvFrame(int sockFd, std::string& payloadOut) {
    uint32_t netLen = 0;
    if (!recvExact(sockFd, &netLen, sizeof(netLen))) {
        return false;
    }
    uint32_t len = ntohl(netLen);
    if (len == 0 || len > MAX_FRAME_SIZE) {
        return false;
    }
    payloadOut.resize(len);
    if (!recvExact(sockFd, payloadOut.data(), len)) {
        return false;
    }
    return true;
}

inline std::vector<std::string> getLocalLanAddresses() {
    std::vector<std::string> results;
    struct ifaddrs* ifaddr = nullptr;
    if (::getifaddrs(&ifaddr) == -1) {
        return results;
    }
    for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        char host[INET_ADDRSTRLEN]{};
        auto* sin = reinterpret_cast<struct sockaddr_in*>(ifa->ifa_addr);
        if (::inet_ntop(AF_INET, &sin->sin_addr, host, sizeof(host))) {
            std::string ip(host);
            if (ip != "127.0.0.1") {
                results.push_back(std::string(ifa->ifa_name) + ": " + ip);
            }
        }
    }
    ::freeifaddrs(ifaddr);
    return results;
}

} // namespace oschat::net
