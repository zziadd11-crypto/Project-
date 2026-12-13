#include "shm_chat_manager.hpp"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace oschat::shm {

namespace {
bool isPidAlive(int32_t pid) {
    if (pid <= 0) return false;
    if (::kill(static_cast<pid_t>(pid), 0) == 0) return true;
    return errno != ESRCH;
}
} // namespace

ShmChatManager::~ShmChatManager() {
    leave();
}

void ShmChatManager::setMessageCallback(MessageCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onMessage_ = std::move(cb);
}

void ShmChatManager::setStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onStatus_ = std::move(cb);
}

void ShmChatManager::setErrorCallback(ErrorCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onError_ = std::move(cb);
}

std::string ShmChatManager::username() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return username_;
}

std::string ShmChatManager::shmName() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return shmName_;
}

void ShmChatManager::emitStatus(bool joined, const std::string& text) {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onStatus_;
    }
    if (cb) cb(joined, text);
}

void ShmChatManager::emitError(const std::string& err) {
    ErrorCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onError_;
    }
    if (cb) cb(err);
}

uint32_t ShmChatManager::pruneDeadParticipantsLocked() {
    uint32_t liveCount = 0;
    for (size_t i = 0; i < MAX_SLOTS; ++i) {
        if (buffer_->participants[i].active) {
            if (!isPidAlive(buffer_->participants[i].pid)) {
                if (buffer_->participants[i].notifySemName[0] != '\0') {
                    ::sem_unlink(buffer_->participants[i].notifySemName);
                }
                std::memset(&buffer_->participants[i], 0, sizeof(ShmParticipant));
            } else {
                ++liveCount;
            }
        }
    }
    buffer_->activeCount = liveCount;
    return liveCount;
}

void ShmChatManager::notifyAllActiveSlotsLocked() {
    for (size_t i = 0; i < MAX_SLOTS; ++i) {
        if (!buffer_->participants[i].active) continue;
        if (static_cast<int>(i) == mySlot_) {
            myNotifySem_.post();
            continue;
        }
        const char* semName = buffer_->participants[i].notifySemName;
        if (semName[0] == '\0') continue;
        sem_t* peerSem = ::sem_open(semName, 0);
        if (peerSem != SEM_FAILED) {
            ::sem_post(peerSem);
            ::sem_close(peerSem);
        }
    }
}

void ShmChatManager::drainNewMessagesLocked(std::vector<ChatEvent>& out) {
    uint64_t latestSeq = buffer_->nextSeqId;
    if (latestSeq <= lastSeenSeq_) {
        return;
    }

    uint64_t earliestAvailable = (latestSeq >= MAX_MESSAGES) ? (latestSeq - MAX_MESSAGES + 1) : 1;
    uint64_t startSeq = std::max(lastSeenSeq_ + 1, earliestAvailable);

    for (uint64_t s = startSeq; s <= latestSeq; ++s) {
        const ShmMessage& msg = buffer_->messages[(s - 1) % MAX_MESSAGES];
        if (msg.seqId != s) continue;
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

bool ShmChatManager::join(const std::string& shmName, const std::string& username, std::string& errorOut) {
    if (joined_.load()) {
        errorOut = "Already attached to shared memory.";
        return false;
    }

    std::string cleanShm = trim(shmName);
    if (cleanShm.empty() || cleanShm[0] != '/') {
        errorOut = "Shared memory name must begin with '/' (e.g. /os_chat_shm_v1).";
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

    std::string mtxName = makeMutexSemName(cleanShm);
    if (!mutexSem_.openOrCreate(mtxName, 1, errorOut)) {
        return false;
    }

    std::vector<ChatEvent> initialMessages;
    uint32_t activeNow = 0;

    {
        SemaphoreGuard lock(mutexSem_);
        if (!lock.locked()) {
            errorOut = "Failed to acquire POSIX mutex semaphore.";
            mutexSem_.close();
            return false;
        }

        int fd = ::shm_open(cleanShm.c_str(), O_CREAT | O_RDWR, 0666);
        if (fd < 0) {
            errorOut = std::string("shm_open() failed: ") + std::strerror(errno);
            mutexSem_.close();
            return false;
        }

        struct stat st{};
        if (::fstat(fd, &st) < 0) {
            errorOut = std::string("fstat() on shared memory failed: ") + std::strerror(errno);
            ::close(fd);
            mutexSem_.close();
            return false;
        }

        if (static_cast<size_t>(st.st_size) < sizeof(SharedChatBuffer)) {
            if (::ftruncate(fd, static_cast<off_t>(sizeof(SharedChatBuffer))) < 0) {
                errorOut = std::string("ftruncate() failed: ") + std::strerror(errno);
                ::close(fd);
                mutexSem_.close();
                return false;
            }
        }

        void* ptr = ::mmap(nullptr, sizeof(SharedChatBuffer), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (ptr == MAP_FAILED) {
            errorOut = std::string("mmap() failed: ") + std::strerror(errno);
            ::close(fd);
            mutexSem_.close();
            return false;
        }

        shmFd_ = fd;
        buffer_ = static_cast<SharedChatBuffer*>(ptr);

        if (buffer_->magic != SHM_MAGIC || buffer_->version != SHM_VERSION || buffer_->initialized != 1) {
            std::memset(buffer_, 0, sizeof(SharedChatBuffer));
            buffer_->magic = SHM_MAGIC;
            buffer_->version = SHM_VERSION;
            buffer_->initialized = 1;
            buffer_->activeCount = 0;
            buffer_->nextSeqId = 0;
        }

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
            ::munmap(buffer_, sizeof(SharedChatBuffer));
            ::close(shmFd_);
            buffer_ = nullptr;
            shmFd_ = -1;
            mutexSem_.close();
            return false;
        }

        std::string ntfName = "/sem_ntf_" + sanitizeShmBaseName(cleanShm) + "_" +
                              std::to_string(::getpid()) + "_" + std::to_string(chosenSlot);
        ::sem_unlink(ntfName.c_str()); // Ensure clean initial count 0
        if (!myNotifySem_.openOrCreate(ntfName, 0, errorOut)) {
            ::munmap(buffer_, sizeof(SharedChatBuffer));
            ::close(shmFd_);
            buffer_ = nullptr;
            shmFd_ = -1;
            mutexSem_.close();
            return false;
        }

        mySlot_ = chosenSlot;
        buffer_->participants[mySlot_].active = 1;
        buffer_->participants[mySlot_].pid = static_cast<int32_t>(::getpid());
        copyFixedStr(buffer_->participants[mySlot_].username, MAX_NAME_LEN, cleanUser);
        copyFixedStr(buffer_->participants[mySlot_].notifySemName, MAX_SEM_NAME_LEN, ntfName);
        buffer_->activeCount += 1;
        activeNow = buffer_->activeCount;

        // Drain existing history before posting our join notification
        lastSeenSeq_ = 0;
        drainNewMessagesLocked(initialMessages);

        // Write a system join event into shared memory
        uint64_t nextSeq = ++buffer_->nextSeqId;
        ShmMessage& msg = buffer_->messages[(nextSeq - 1) % MAX_MESSAGES];
        msg.seqId = nextSeq;
        msg.timestamp = static_cast<uint64_t>(std::time(nullptr));
        msg.senderPid = static_cast<int32_t>(::getpid());
        msg.isSystem = 1;
        copyFixedStr(msg.sender, MAX_NAME_LEN, "IPC System");
        copyFixedStr(msg.text, MAX_TEXT_LEN,
                     cleanUser + " (PID " + std::to_string(::getpid()) + ") attached to shared memory.");

        notifyAllActiveSlotsLocked();
    }

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        shmName_ = cleanShm;
        mutexSemName_ = mtxName;
        username_ = cleanUser;
    }

    leaving_.store(false);
    joined_.store(true);
    running_.store(true);

    // Deliver any pre-existing history
    if (!initialMessages.empty()) {
        MessageCallback cb;
        {
            std::lock_guard<std::mutex> lock(cbMutex_);
            cb = onMessage_;
        }
        if (cb) {
            for (const auto& ev : initialMessages) {
                cb(ev);
            }
        }
    }

    emitStatus(true, "Attached to " + cleanShm + " (PID " + std::to_string(::getpid()) +
                         ", Slot #" + std::to_string(mySlot_) + ", Active: " + std::to_string(activeNow) + ")");

    readerThread_ = std::thread(&ShmChatManager::readerLoop, this);
    return true;
}

void ShmChatManager::leave() {
    if (leaving_.exchange(true)) {
        if (readerThread_.joinable() && readerThread_.get_id() != std::this_thread::get_id()) {
            readerThread_.join();
        }
        return;
    }

    bool wasJoined = joined_.exchange(false);
    running_.store(false);
    myNotifySem_.post();

    if (readerThread_.joinable() && readerThread_.get_id() != std::this_thread::get_id()) {
        readerThread_.join();
    }

    bool shouldUnlinkGlobal = false;
    std::string shmToUnlink;

    if (buffer_ != nullptr && mutexSem_.isOpen()) {
        SemaphoreGuard lock(mutexSem_);
        if (lock.locked()) {
            if (mySlot_ >= 0 && mySlot_ < static_cast<int>(MAX_SLOTS)) {
                std::memset(&buffer_->participants[mySlot_], 0, sizeof(ShmParticipant));
            }
            uint32_t remaining = pruneDeadParticipantsLocked();

            if (remaining > 0 && wasJoined) {
                uint64_t nextSeq = ++buffer_->nextSeqId;
                ShmMessage& msg = buffer_->messages[(nextSeq - 1) % MAX_MESSAGES];
                msg.seqId = nextSeq;
                msg.timestamp = static_cast<uint64_t>(std::time(nullptr));
                msg.senderPid = static_cast<int32_t>(::getpid());
                msg.isSystem = 1;
                copyFixedStr(msg.sender, MAX_NAME_LEN, "IPC System");
                copyFixedStr(msg.text, MAX_TEXT_LEN,
                             username_ + " (PID " + std::to_string(::getpid()) + ") detached from shared memory.");
                notifyAllActiveSlotsLocked();
            }

            if (remaining == 0) {
                shouldUnlinkGlobal = true;
                shmToUnlink = shmName_;
            }
        }

        ::munmap(buffer_, sizeof(SharedChatBuffer));
        buffer_ = nullptr;
        if (shmFd_ >= 0) {
            ::close(shmFd_);
            shmFd_ = -1;
        }
        if (shouldUnlinkGlobal && !shmToUnlink.empty()) {
            ::shm_unlink(shmToUnlink.c_str());
        }
    }

    myNotifySem_.unlink();
    if (shouldUnlinkGlobal) {
        mutexSem_.unlink();
    } else {
        mutexSem_.close();
    }

    mySlot_ = -1;

    if (wasJoined) {
        emitStatus(false, shouldUnlinkGlobal
                              ? "Detached (shared memory & semaphores cleaned up)"
                              : "Detached from shared memory");
    }
    leaving_.store(false);
}

bool ShmChatManager::sendMessage(const std::string& text, std::string& errorOut) {
    if (!joined_.load() || buffer_ == nullptr) {
        errorOut = "Not attached to shared memory. Click Join/Connect first.";
        return false;
    }

    std::string msgErr;
    if (!isValidMessage(text, msgErr)) {
        errorOut = msgErr;
        return false;
    }

    std::string cleanText = trim(text);
    std::string user = username();

    SemaphoreGuard lock(mutexSem_);
    if (!lock.locked()) {
        errorOut = "Failed to acquire semaphore mutex for write.";
        return false;
    }

    uint64_t nextSeq = ++buffer_->nextSeqId;
    ShmMessage& msg = buffer_->messages[(nextSeq - 1) % MAX_MESSAGES];
    msg.seqId = nextSeq;
    msg.timestamp = static_cast<uint64_t>(std::time(nullptr));
    msg.senderPid = static_cast<int32_t>(::getpid());
    msg.isSystem = 0;
    copyFixedStr(msg.sender, MAX_NAME_LEN, user);
    copyFixedStr(msg.text, MAX_TEXT_LEN, cleanText);

    notifyAllActiveSlotsLocked();
    return true;
}

int ShmChatManager::activeParticipantCount() {
    if (!joined_.load() || buffer_ == nullptr || !mutexSem_.isOpen()) {
        return 0;
    }
    SemaphoreGuard lock(mutexSem_);
    if (!lock.locked()) return 0;
    return static_cast<int>(pruneDeadParticipantsLocked());
}

std::vector<ChatEvent> ShmChatManager::readMissedMessages() {
    std::vector<ChatEvent> events;
    if (!joined_.load() || buffer_ == nullptr || !mutexSem_.isOpen()) {
        return events;
    }
    SemaphoreGuard lock(mutexSem_);
    if (lock.locked()) {
        drainNewMessagesLocked(events);
    }
    return events;
}

void ShmChatManager::readerLoop() {
    while (running_.load()) {
        // Wait cleanly on POSIX semaphore with 200ms timeout so leave() never deadlocks
        myNotifySem_.timedWaitMs(200);
        if (!running_.load()) {
            break;
        }

        std::vector<ChatEvent> batch;
        {
            SemaphoreGuard lock(mutexSem_);
            if (lock.locked() && buffer_ != nullptr) {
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
                for (const auto& ev : batch) {
                    cb(ev);
                }
            }
        }
    }
}

} // namespace oschat::shm
