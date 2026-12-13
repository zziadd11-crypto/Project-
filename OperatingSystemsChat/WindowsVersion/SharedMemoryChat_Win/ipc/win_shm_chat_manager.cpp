#include "win_shm_chat_manager.hpp"

namespace oschat::win_shm {

namespace {
bool isPidAlive(uint32_t pid) {
    if (pid == 0) return false;
    if (pid == ::GetCurrentProcessId()) return true;
    HANDLE hProc = ::OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (hProc == nullptr) {
        return ::GetLastError() == ERROR_ACCESS_DENIED;
    }
    DWORD waitRes = ::WaitForSingleObject(hProc, 0);
    ::CloseHandle(hProc);
    return waitRes == WAIT_TIMEOUT;
}
} // namespace

WinShmChatManager::~WinShmChatManager() {
    leave();
}

void WinShmChatManager::setMessageCallback(MessageCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onMessage_ = std::move(cb);
}

void WinShmChatManager::setStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onStatus_ = std::move(cb);
}

void WinShmChatManager::setErrorCallback(ErrorCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onError_ = std::move(cb);
}

std::string WinShmChatManager::username() const {
    std::lock_guard<std::mutex> lock(localMutex_);
    return username_;
}

std::string WinShmChatManager::mapName() const {
    std::lock_guard<std::mutex> lock(localMutex_);
    return mapName_;
}

void WinShmChatManager::emitStatus(bool joined, const std::string& text) {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onStatus_;
    }
    if (cb) cb(joined, text);
}

void WinShmChatManager::validateAndRepairStateLocked(bool abandoned) {
    if (buffer_ == nullptr) return;

    if (buffer_->magic != SHM_MAGIC || buffer_->version != SHM_VERSION || buffer_->initialized != 1) {
        std::memset(buffer_, 0, sizeof(SharedChatBuffer));
        buffer_->magic = SHM_MAGIC;
        buffer_->version = SHM_VERSION;
        buffer_->initialized = 1;
        if (abandoned) recoveryCount_.fetch_add(1);
        return;
    }

    if (!abandoned && buffer_->writeInProgress == 0) {
        return;
    }

    // A previous owner terminated while holding the Windows mutex (WAIT_ABANDONED)
    // or left writeInProgress set. Validate and repair every ring buffer invariant.
    recoveryCount_.fetch_add(1);

    if (buffer_->writeInProgress != 0) {
        uint32_t idx = buffer_->pendingMsgIndex;
        if (idx < MAX_MESSAGES && buffer_->messages[idx].commitState != 1) {
            std::memset(&buffer_->messages[idx], 0, sizeof(ShmMessage));
        }
        buffer_->writeInProgress = 0;
        buffer_->pendingMsgIndex = 0;
    }

    // Recompute highest valid committed sequence ID and sanitize all message slots
    uint64_t maxCommittedSeq = 0;
    for (size_t i = 0; i < MAX_MESSAGES; ++i) {
        ShmMessage& m = buffer_->messages[i];
        if (m.commitState != 1 || m.seqId == 0 || ((m.seqId - 1) % MAX_MESSAGES) != i) {
            std::memset(&m, 0, sizeof(ShmMessage));
            continue;
        }
        m.sender[MAX_NAME_LEN - 1] = '\0';
        m.text[MAX_TEXT_LEN - 1] = '\0';
        if (m.seqId > maxCommittedSeq) {
            maxCommittedSeq = m.seqId;
        }
    }

    buffer_->nextSeqId = maxCommittedSeq;
    pruneDeadParticipantsLocked();
}

void WinShmChatManager::writeMessageCommittedLocked(uint32_t senderPid,
                                                  uint8_t isSystem,
                                                  const std::string& sender,
                                                  const std::string& text) {
    uint64_t newSeq = buffer_->nextSeqId + 1;
    uint32_t idx = static_cast<uint32_t>((newSeq - 1) % MAX_MESSAGES);

    // Transactional write: mark in-progress and uncommitted before mutating slot,
    // and only advance nextSeqId after commitState = 1.
    buffer_->pendingMsgIndex = idx;
    buffer_->writeInProgress = 1;

    ShmMessage& msg = buffer_->messages[idx];
    msg.commitState = 0;
    msg.seqId = newSeq;
    msg.timestamp = static_cast<uint64_t>(std::time(nullptr));
    msg.senderPid = senderPid;
    msg.isSystem = isSystem;
    copyFixedStr(msg.sender, MAX_NAME_LEN, sender);
    copyFixedStr(msg.text, MAX_TEXT_LEN, text);
    msg.commitState = 1;

    buffer_->nextSeqId = newSeq;
    buffer_->writeInProgress = 0;
    buffer_->pendingMsgIndex = 0;
}

uint32_t WinShmChatManager::pruneDeadParticipantsLocked() {
    uint32_t liveCount = 0;
    for (size_t i = 0; i < MAX_SLOTS; ++i) {
        if (buffer_->participants[i].active) {
            if (!isPidAlive(buffer_->participants[i].pid)) {
                std::memset(&buffer_->participants[i], 0, sizeof(ShmParticipant));
            } else {
                buffer_->participants[i].username[MAX_NAME_LEN - 1] = '\0';
                buffer_->participants[i].notifySemName[MAX_SEM_NAME_LEN - 1] = '\0';
                ++liveCount;
            }
        }
    }
    buffer_->activeCount = liveCount;
    return liveCount;
}

void WinShmChatManager::notifyAllActiveSlotsLocked() {
    for (size_t i = 0; i < MAX_SLOTS; ++i) {
        if (!buffer_->participants[i].active) continue;
        if (static_cast<int>(i) == mySlot_) {
            myNotifySem_.release(1);
            continue;
        }
        const char* semName = buffer_->participants[i].notifySemName;
        if (semName[0] == '\0') continue;
        HANDLE peerSem = ::OpenSemaphoreA(SEMAPHORE_MODIFY_STATE, FALSE, semName);
        if (peerSem != nullptr) {
            ::ReleaseSemaphore(peerSem, 1, nullptr);
            ::CloseHandle(peerSem);
        }
    }
}

void WinShmChatManager::drainNewMessagesLocked(std::vector<ChatEvent>& out) {
    uint64_t latestSeq = buffer_->nextSeqId;
    if (latestSeq <= lastSeenSeq_) return;

    uint64_t earliestAvailable = (latestSeq >= MAX_MESSAGES) ? (latestSeq - MAX_MESSAGES + 1) : 1;
    uint64_t startSeq = std::max(lastSeenSeq_ + 1, earliestAvailable);

    for (uint64_t s = startSeq; s <= latestSeq; ++s) {
        const ShmMessage& msg = buffer_->messages[(s - 1) % MAX_MESSAGES];
        if (msg.commitState != 1 || msg.seqId != s) continue;
        ChatEvent ev;
        ev.seqId = msg.seqId;
        ev.timestamp = formatTimestamp(msg.timestamp);
        ev.sender = std::string(msg.sender);
        ev.text = std::string(msg.text);
        ev.senderPid = msg.senderPid;
        ev.isSystem = (msg.isSystem != 0);
        out.push_back(std::move(ev));
    }
    lastSeenSeq_ = latestSeq;
}

bool WinShmChatManager::join(const std::string& mapName, const std::string& username, std::string& errorOut) {
    if (joined_.load()) {
        errorOut = "Already attached to shared memory.";
        return false;
    }

    std::string cleanMap = trim(mapName);
    if (cleanMap.empty()) {
        errorOut = "Shared memory mapping name cannot be empty.";
        return false;
    }

    std::string userErr;
    if (!isValidUsername(username, userErr)) {
        errorOut = userErr;
        return false;
    }
    std::string cleanUser = trim(username);

    if (readerThread_.joinable() && readerThread_.get_id() != std::this_thread::get_id()) {
        readerThread_.join();
    }

    std::string mtxName = makeMutexName(cleanMap);
    if (!stateMutex_.createOrOpen(mtxName, errorOut)) {
        return false;
    }

    std::vector<ChatEvent> initialMessages;
    uint32_t activeNow = 0;

    {
        WinMutexGuard lock(stateMutex_);
        if (!lock.locked()) {
            errorOut = "Failed to acquire Windows mutex.";
            stateMutex_.close();
            return false;
        }

        HANDLE hMap = ::CreateFileMappingA(
            INVALID_HANDLE_VALUE,
            nullptr,
            PAGE_READWRITE,
            0,
            static_cast<DWORD>(sizeof(SharedChatBuffer)),
            cleanMap.c_str());
        if (hMap == nullptr) {
            errorOut = "CreateFileMappingA() failed with error " + std::to_string(::GetLastError());
            stateMutex_.close();
            return false;
        }

        void* ptr = ::MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedChatBuffer));
        if (ptr == nullptr) {
            errorOut = "MapViewOfFile() failed with error " + std::to_string(::GetLastError());
            ::CloseHandle(hMap);
            stateMutex_.close();
            return false;
        }

        hMapFile_ = hMap;
        buffer_ = static_cast<SharedChatBuffer*>(ptr);

        validateAndRepairStateLocked(lock.wasAbandoned());
        pruneDeadParticipantsLocked();

        int chosenSlot = -1;
        for (size_t i = 0; i < MAX_SLOTS; ++i) {
            if (!buffer_->participants[i].active) {
                chosenSlot = static_cast<int>(i);
                break;
            }
        }

        if (chosenSlot < 0) {
            errorOut = "Shared memory participant limit (16 processes) reached.";
            ::UnmapViewOfFile(buffer_);
            ::CloseHandle(hMapFile_);
            buffer_ = nullptr;
            hMapFile_ = nullptr;
            stateMutex_.close();
            return false;
        }

        uint32_t pid = ::GetCurrentProcessId();
        std::string ntfName = "Local\\os_chat_ntf_" + sanitizeBaseName(cleanMap) + "_" +
                              std::to_string(pid) + "_" + std::to_string(chosenSlot);
        if (!myNotifySem_.createOrOpen(ntfName, 0, 4096, errorOut)) {
            ::UnmapViewOfFile(buffer_);
            ::CloseHandle(hMapFile_);
            buffer_ = nullptr;
            hMapFile_ = nullptr;
            stateMutex_.close();
            return false;
        }

        mySlot_ = chosenSlot;
        buffer_->participants[mySlot_].active = 1;
        buffer_->participants[mySlot_].pid = pid;
        copyFixedStr(buffer_->participants[mySlot_].username, MAX_NAME_LEN, cleanUser);
        copyFixedStr(buffer_->participants[mySlot_].notifySemName, MAX_SEM_NAME_LEN, ntfName);
        buffer_->activeCount += 1;
        activeNow = buffer_->activeCount;

        lastSeenSeq_ = 0;
        drainNewMessagesLocked(initialMessages);

        writeMessageCommittedLocked(
            pid,
            1,
            "IPC System",
            cleanUser + " (PID " + std::to_string(pid) + ") attached to shared memory.");

        notifyAllActiveSlotsLocked();
    }

    {
        std::lock_guard<std::mutex> lock(localMutex_);
        mapName_ = cleanMap;
        username_ = cleanUser;
    }

    leaving_.store(false);
    joined_.store(true);
    running_.store(true);

    if (!initialMessages.empty()) {
        MessageCallback cb;
        {
            std::lock_guard<std::mutex> lock(cbMutex_);
            cb = onMessage_;
        }
        if (cb) {
            for (const auto& ev : initialMessages) cb(ev);
        }
    }

    emitStatus(true, "Attached to " + cleanMap + " (PID " + std::to_string(::GetCurrentProcessId()) +
                         ", Slot #" + std::to_string(mySlot_) + ", Active: " + std::to_string(activeNow) + ")");

    readerThread_ = std::thread(&WinShmChatManager::readerLoop, this);
    return true;
}

void WinShmChatManager::leave() {
    if (leaving_.exchange(true)) {
        if (readerThread_.joinable() && readerThread_.get_id() != std::this_thread::get_id()) {
            readerThread_.join();
        }
        return;
    }

    bool wasJoined = joined_.exchange(false);
    running_.store(false);
    myNotifySem_.release(1);

    if (readerThread_.joinable() && readerThread_.get_id() != std::this_thread::get_id()) {
        readerThread_.join();
    }

    if (buffer_ != nullptr && stateMutex_.isOpen()) {
        {
            WinMutexGuard lock(stateMutex_);
            if (lock.locked()) {
                validateAndRepairStateLocked(lock.wasAbandoned());
                if (mySlot_ >= 0 && mySlot_ < static_cast<int>(MAX_SLOTS)) {
                    std::memset(&buffer_->participants[mySlot_], 0, sizeof(ShmParticipant));
                }
                uint32_t remaining = pruneDeadParticipantsLocked();
                if (remaining > 0 && wasJoined) {
                    writeMessageCommittedLocked(
                        ::GetCurrentProcessId(),
                        1,
                        "IPC System",
                        username_ + " (PID " + std::to_string(::GetCurrentProcessId()) + ") detached from shared memory.");
                    notifyAllActiveSlotsLocked();
                }
            }
        }

        ::UnmapViewOfFile(buffer_);
        buffer_ = nullptr;
        if (hMapFile_ != nullptr) {
            ::CloseHandle(hMapFile_);
            hMapFile_ = nullptr;
        }
    }

    myNotifySem_.close();
    stateMutex_.close();
    mySlot_ = -1;

    if (wasJoined) {
        emitStatus(false, "Detached from shared memory (Win32 mutex & handles closed)");
    }
    leaving_.store(false);
}

bool WinShmChatManager::sendMessage(const std::string& text, std::string& errorOut) {
    if (!joined_.load() || buffer_ == nullptr) {
        errorOut = "Not attached to shared memory. Click Join / Connect first.";
        return false;
    }

    std::string msgErr;
    if (!isValidMessage(text, msgErr)) {
        errorOut = msgErr;
        return false;
    }

    std::string cleanText = trim(text);
    std::string user = username();

    WinMutexGuard lock(stateMutex_);
    if (!lock.locked()) {
        errorOut = "Failed to acquire Windows mutex.";
        return false;
    }

    validateAndRepairStateLocked(lock.wasAbandoned());
    writeMessageCommittedLocked(::GetCurrentProcessId(), 0, user, cleanText);
    notifyAllActiveSlotsLocked();
    return true;
}

int WinShmChatManager::activeParticipantCount() {
    if (!joined_.load() || buffer_ == nullptr || !stateMutex_.isOpen()) return 0;
    WinMutexGuard lock(stateMutex_);
    if (!lock.locked()) return 0;
    validateAndRepairStateLocked(lock.wasAbandoned());
    return static_cast<int>(pruneDeadParticipantsLocked());
}

bool WinShmChatManager::debugAcquireMutexForCrashTest(std::string& errorOut) {
    if (!joined_.load() || buffer_ == nullptr || !stateMutex_.isOpen()) {
        errorOut = "Must be joined before acquiring crash-test mutex.";
        return false;
    }
    auto res = stateMutex_.lockInfinite();
    if (res == WinNamedMutex::AcquireResult::FAILED) {
        errorOut = "lockInfinite failed.";
        return false;
    }
    if (res == WinNamedMutex::AcquireResult::ABANDONED) {
        validateAndRepairStateLocked(true);
    }
    // Intentionally mark an incomplete transaction in shared memory so the
    // surviving process must both handle WAIT_ABANDONED and repair the queue.
    uint32_t dirtyIdx = static_cast<uint32_t>(buffer_->nextSeqId % MAX_MESSAGES);
    buffer_->pendingMsgIndex = dirtyIdx;
    buffer_->writeInProgress = 1;
    buffer_->messages[dirtyIdx].commitState = 0;
    buffer_->messages[dirtyIdx].seqId = buffer_->nextSeqId + 999; // Corrupted seqId
    copyFixedStr(buffer_->messages[dirtyIdx].text, MAX_TEXT_LEN, "CORRUPTED_PARTIAL_WRITE");
    return true;
}

void WinShmChatManager::readerLoop() {
    while (running_.load()) {
        myNotifySem_.waitTimeoutMs(200);
        if (!running_.load()) break;

        std::vector<ChatEvent> batch;
        {
            WinMutexGuard lock(stateMutex_);
            if (lock.locked() && buffer_ != nullptr) {
                validateAndRepairStateLocked(lock.wasAbandoned());
                drainNewMessagesLocked(batch);
            }
        }

        if (!batch.empty()) {
            MessageCallback cb;
            {
                std::lock_guard<std::mutex> lock(cbMutex_);
                cb = onMessage_;
            }
            if (cb) {
                for (const auto& ev : batch) cb(ev);
            }
        }
    }
}

} // namespace oschat::win_shm
