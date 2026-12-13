#pragma once

#include <cstdint>
#include <ctime>
#include <cstring>
#include <string>

namespace oschat::shm {

constexpr const char* DEFAULT_SHM_NAME = "/os_chat_shm_v1";
constexpr uint32_t SHM_MAGIC = 0x4F534348; // "OSCH"
constexpr uint32_t SHM_VERSION = 1;
constexpr size_t MAX_SLOTS = 16;
constexpr size_t MAX_MESSAGES = 128;
constexpr size_t MAX_NAME_LEN = 32;
constexpr size_t MAX_TEXT_LEN = 512;
constexpr size_t MAX_SEM_NAME_LEN = 64;

// Fixed-size POD structures only (no pointers or std::string) so data is valid
// across independent process virtual address spaces via mmap().
struct ShmMessage {
    uint64_t seqId;
    uint64_t timestamp;
    int32_t senderPid;
    uint8_t isSystem;
    char sender[MAX_NAME_LEN];
    char text[MAX_TEXT_LEN];
};

struct ShmParticipant {
    uint8_t active;
    int32_t pid;
    char username[MAX_NAME_LEN];
    char notifySemName[MAX_SEM_NAME_LEN];
};

struct SharedChatBuffer {
    uint32_t magic;
    uint32_t version;
    uint32_t initialized;
    uint32_t activeCount;
    uint64_t nextSeqId;
    ShmParticipant participants[MAX_SLOTS];
    ShmMessage messages[MAX_MESSAGES];
};

inline std::string trim(const std::string& input) {
    size_t start = input.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = input.find_last_not_of(" \t\r\n");
    return input.substr(start, end - start + 1);
}

inline std::string formatTimestamp(uint64_t epochSec) {
    std::time_t t = static_cast<std::time_t>(epochSec);
    std::tm tmBuf{};
    localtime_r(&t, &tmBuf);
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
    return std::string(buf);
}

inline std::string currentTimestamp() {
    return formatTimestamp(static_cast<uint64_t>(std::time(nullptr)));
}

inline void copyFixedStr(char* dst, size_t dstSize, const std::string& src) {
    if (dstSize == 0) return;
    std::memset(dst, 0, dstSize);
    size_t n = std::min(dstSize - 1, src.size());
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

inline std::string sanitizeShmBaseName(const std::string& shmName) {
    std::string out;
    for (char c : shmName) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            out.push_back(c);
        }
    }
    if (out.empty()) out = "oschat";
    if (out.size() > 24) out = out.substr(0, 24);
    return out;
}

inline std::string makeMutexSemName(const std::string& shmName) {
    return "/sem_mtx_" + sanitizeShmBaseName(shmName);
}

inline bool isValidUsername(const std::string& username, std::string& errorOut) {
    std::string clean = trim(username);
    if (clean.empty()) {
        errorOut = "Username cannot be empty.";
        return false;
    }
    if (clean.size() >= MAX_NAME_LEN) {
        errorOut = "Username must be under 32 characters.";
        return false;
    }
    return true;
}

inline bool isValidMessage(const std::string& msg, std::string& errorOut) {
    std::string clean = trim(msg);
    if (clean.empty()) {
        errorOut = "Cannot send an empty message.";
        return false;
    }
    if (clean.size() >= MAX_TEXT_LEN) {
        errorOut = "Message must be under 512 characters.";
        return false;
    }
    return true;
}

} // namespace oschat::shm
