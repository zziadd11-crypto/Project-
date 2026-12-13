#pragma once

#include "../common/shm_protocol.hpp"
#include "../synchronization/semaphore_lock.hpp"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace oschat::shm {

struct ChatEvent {
    uint64_t seqId{0};
    std::string timestamp;
    std::string sender;
    std::string text;
    int32_t senderPid{0};
    bool isSystem{false};
};

class ShmChatManager {
public:
    using MessageCallback = std::function<void(const ChatEvent&)>;
    using StatusCallback = std::function<void(bool joined, const std::string& statusText)>;
    using ErrorCallback = std::function<void(const std::string& errorText)>;

    ShmChatManager() = default;
    ~ShmChatManager();

    ShmChatManager(const ShmChatManager&) = delete;
    ShmChatManager& operator=(const ShmChatManager&) = delete;

    void setMessageCallback(MessageCallback cb);
    void setStatusCallback(StatusCallback cb);
    void setErrorCallback(ErrorCallback cb);

    bool join(const std::string& shmName, const std::string& username, std::string& errorOut);
    void leave();
    bool sendMessage(const std::string& text, std::string& errorOut);

    bool isJoined() const { return joined_.load(); }
    std::string username() const;
    std::string shmName() const;
    int activeParticipantCount();

    // Utility for deterministic single-shot tests or status inspection
    std::vector<ChatEvent> readMissedMessages();

private:
    void readerLoop();
    void drainNewMessagesLocked(std::vector<ChatEvent>& out);
    void notifyAllActiveSlotsLocked();
    uint32_t pruneDeadParticipantsLocked();
    void emitStatus(bool joined, const std::string& text);
    void emitError(const std::string& err);

    std::atomic<bool> joined_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> leaving_{false};

    int shmFd_{-1};
    SharedChatBuffer* buffer_{nullptr};
    int mySlot_{-1};
    uint64_t lastSeenSeq_{0};

    std::string shmName_;
    std::string mutexSemName_;
    std::string username_;

    NamedSemaphore mutexSem_;
    NamedSemaphore myNotifySem_;

    std::thread readerThread_;
    mutable std::mutex stateMutex_;
    std::mutex cbMutex_;
    MessageCallback onMessage_;
    StatusCallback onStatus_;
    ErrorCallback onError_;
};

} // namespace oschat::shm
