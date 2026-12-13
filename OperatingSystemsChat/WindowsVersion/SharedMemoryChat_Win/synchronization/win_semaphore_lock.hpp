#pragma once

#include "../common/win_shm_protocol.hpp"
#include <string>

namespace oschat::win_shm {

// Native Windows Kernel Mutex (CreateMutexA / WaitForSingleObject / ReleaseMutex / CloseHandle)
// Supports WAIT_ABANDONED detection so crash recovery can repair shared memory safely.
class WinNamedMutex {
public:
    enum class AcquireResult {
        ACQUIRED,
        ABANDONED,
        FAILED
    };

    WinNamedMutex() = default;
    ~WinNamedMutex();

    WinNamedMutex(const WinNamedMutex&) = delete;
    WinNamedMutex& operator=(const WinNamedMutex&) = delete;

    bool createOrOpen(const std::string& name, std::string& errorOut);
    AcquireResult lockInfinite();
    AcquireResult lockTimeoutMs(DWORD timeoutMs);
    bool unlock();
    void close();

    bool isOpen() const { return handle_ != nullptr; }
    const std::string& name() const { return name_; }

private:
    std::string name_;
    HANDLE handle_{nullptr};
};

// RAII Mutex Guard preserving ownership acquisition on WAIT_ABANDONED
class WinMutexGuard {
public:
    explicit WinMutexGuard(WinNamedMutex& mtx);
    ~WinMutexGuard();

    WinMutexGuard(const WinMutexGuard&) = delete;
    WinMutexGuard& operator=(const WinMutexGuard&) = delete;

    bool locked() const { return locked_; }
    bool wasAbandoned() const { return abandoned_; }

private:
    WinNamedMutex& mtx_;
    bool locked_{false};
    bool abandoned_{false};
};

// Native Windows Counting Semaphore (CreateSemaphoreA / OpenSemaphoreA / WaitForSingleObject / ReleaseSemaphore)
// Used for non-blocking message availability notifications between independent processes.
class WinNamedSemaphore {
public:
    WinNamedSemaphore() = default;
    ~WinNamedSemaphore();

    WinNamedSemaphore(const WinNamedSemaphore&) = delete;
    WinNamedSemaphore& operator=(const WinNamedSemaphore&) = delete;

    bool createOrOpen(const std::string& name, LONG initialCount, LONG maxCount, std::string& errorOut);
    bool openExisting(const std::string& name, std::string& errorOut);
    bool waitInfinite();
    bool waitTimeoutMs(DWORD timeoutMs);
    bool release(LONG count = 1);
    void close();

    bool isOpen() const { return handle_ != nullptr; }
    const std::string& name() const { return name_; }

private:
    std::string name_;
    HANDLE handle_{nullptr};
};

class WinSemaphoreGuard {
public:
    explicit WinSemaphoreGuard(WinNamedSemaphore& sem);
    ~WinSemaphoreGuard();

    WinSemaphoreGuard(const WinSemaphoreGuard&) = delete;
    WinSemaphoreGuard& operator=(const WinSemaphoreGuard&) = delete;

    bool locked() const { return locked_; }

private:
    WinNamedSemaphore& sem_;
    bool locked_{false};
};

} // namespace oschat::win_shm
