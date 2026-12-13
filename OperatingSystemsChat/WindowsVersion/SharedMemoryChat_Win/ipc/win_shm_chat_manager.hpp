#pragma once

#include "../common/win_shm_protocol.hpp"
#include "../synchronization/win_semaphore_lock.hpp"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace oschat::win_shm {

struct ChatEvent {
    uint64_t seqId{0};
    std::string timestamp;
    std::string sender;
    std::string text;
    uint32_t senderPid{0};
    bool isSystem{false};
};

class WinShmChatManager {
public:
    using MessageCallback = std::function<void(const ChatEvent&)>;
    using StatusCallback = std::function<void(bool joined, const std::string& statusText)>;
    using ErrorCallback = std::function<void(const std::string& errorText)>;

    WinShmChatManager() = default;
    ~WinShmChatManager();

    WinShmChatManager(const WinShmChatManager&) = delete;
    WinShmChatManager& operator=(const WinShmChatManager&) = delete;

    void setMessageCallback(MessageCallback cb);
    void setStatusCallback(StatusCallback cb);
    void setErrorCallback(ErrorCallback cb);

    bool join(const std::string& mapName, const std::string& username, std::string& errorOut);
    void leave();
    bool sendMessage(const std::string& text, std::string& errorOut);

    bool isJoined() const { return joined_.load(); }
    std::string username() const;
    std::string mapName() const;
    int activeParticipantCount();
    uint64_t recoveryCount() const { return recoveryCount_.load(); }

    // Exposed strictly for deterministic crash-recovery testing (simulates a process
    // dying while holding the Windows mutex and mid-write in shared memory).
    bool debugAcquireMutexForCrashTest(std::string& errorOut);

private:
    void readerLoop();
    void validateAndRepairStateLocked(bool abandoned);
    void writeMessageCommittedLocked(uint32_t senderPid, uint8_t isSystem,
                                     const std::string& sender, const std::string& text);
    void drainNewMessagesLocked(std::vector<ChatEvent>& out);
    void notifyAllActiveSlotsLocked();
    uint32_t pruneDeadParticipantsLocked();
    void emitStatus(bool joined, const std::string& text);

    std::atomic<bool> joined_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> leaving_{false};
    std::atomic<uint64_t> recoveryCount_{0};

    HANDLE hMapFile_{nullptr};
    SharedChatBuffer* buffer_{nullptr};
    int mySlot_{-1};
    uint64_t lastSeenSeq_{0};

    std::string mapName_;
    std::string username_;

    WinNamedMutex stateMutex_;
    WinNamedSemaphore myNotifySem_;

    std::thread readerThread_;
    mutable std::mutex localMutex_;
    std::mutex cbMutex_;
    MessageCallback onMessage_;
    StatusCallback onStatus_;
    ErrorCallback onError_;
};

} // namespace oschat::win_shm
