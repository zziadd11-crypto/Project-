#include "win_semaphore_lock.hpp"

namespace oschat::win_shm {

// ============================================================================
// WinNamedMutex
// ============================================================================

WinNamedMutex::~WinNamedMutex() {
    close();
}

bool WinNamedMutex::createOrOpen(const std::string& name, std::string& errorOut) {
    close();
    HANDLE h = ::CreateMutexA(nullptr, FALSE, name.c_str());
    if (h == nullptr) {
        errorOut = "CreateMutexA(" + name + ") failed with error " + std::to_string(::GetLastError());
        return false;
    }
    name_ = name;
    handle_ = h;
    return true;
}

WinNamedMutex::AcquireResult WinNamedMutex::lockInfinite() {
    if (!isOpen()) return AcquireResult::FAILED;
    DWORD res = ::WaitForSingleObject(handle_, INFINITE);
    if (res == WAIT_OBJECT_0) return AcquireResult::ACQUIRED;
    if (res == WAIT_ABANDONED) return AcquireResult::ABANDONED; // Caller now owns mutex; must validate shared state
    return AcquireResult::FAILED;
}

WinNamedMutex::AcquireResult WinNamedMutex::lockTimeoutMs(DWORD timeoutMs) {
    if (!isOpen()) return AcquireResult::FAILED;
    DWORD res = ::WaitForSingleObject(handle_, timeoutMs);
    if (res == WAIT_OBJECT_0) return AcquireResult::ACQUIRED;
    if (res == WAIT_ABANDONED) return AcquireResult::ABANDONED;
    return AcquireResult::FAILED;
}

bool WinNamedMutex::unlock() {
    if (!isOpen()) return false;
    return ::ReleaseMutex(handle_) != 0;
}

void WinNamedMutex::close() {
    if (handle_ != nullptr) {
        ::CloseHandle(handle_);
        handle_ = nullptr;
    }
}

WinMutexGuard::WinMutexGuard(WinNamedMutex& mtx) : mtx_(mtx) {
    auto res = mtx_.lockInfinite();
    if (res == WinNamedMutex::AcquireResult::ACQUIRED) {
        locked_ = true;
        abandoned_ = false;
    } else if (res == WinNamedMutex::AcquireResult::ABANDONED) {
        locked_ = true;
        abandoned_ = true;
    }
}

WinMutexGuard::~WinMutexGuard() {
    if (locked_) {
        mtx_.unlock();
    }
}

// ============================================================================
// WinNamedSemaphore
// ============================================================================

WinNamedSemaphore::~WinNamedSemaphore() {
    close();
}

bool WinNamedSemaphore::createOrOpen(const std::string& name, LONG initialCount, LONG maxCount, std::string& errorOut) {
    close();
    HANDLE h = ::CreateSemaphoreA(nullptr, initialCount, maxCount, name.c_str());
    if (h == nullptr) {
        errorOut = "CreateSemaphoreA(" + name + ") failed with error " + std::to_string(::GetLastError());
        return false;
    }
    name_ = name;
    handle_ = h;
    return true;
}

bool WinNamedSemaphore::openExisting(const std::string& name, std::string& errorOut) {
    close();
    HANDLE h = ::OpenSemaphoreA(SEMAPHORE_MODIFY_STATE | SYNCHRONIZE, FALSE, name.c_str());
    if (h == nullptr) {
        errorOut = "OpenSemaphoreA(" + name + ") failed with error " + std::to_string(::GetLastError());
        return false;
    }
    name_ = name;
    handle_ = h;
    return true;
}

bool WinNamedSemaphore::waitInfinite() {
    if (!isOpen()) return false;
    return ::WaitForSingleObject(handle_, INFINITE) == WAIT_OBJECT_0;
}

bool WinNamedSemaphore::waitTimeoutMs(DWORD timeoutMs) {
    if (!isOpen()) return false;
    return ::WaitForSingleObject(handle_, timeoutMs) == WAIT_OBJECT_0;
}

bool WinNamedSemaphore::release(LONG count) {
    if (!isOpen()) return false;
    return ::ReleaseSemaphore(handle_, count, nullptr) != 0;
}

void WinNamedSemaphore::close() {
    if (handle_ != nullptr) {
        ::CloseHandle(handle_);
        handle_ = nullptr;
    }
}

WinSemaphoreGuard::WinSemaphoreGuard(WinNamedSemaphore& sem) : sem_(sem) {
    locked_ = sem_.waitInfinite();
}

WinSemaphoreGuard::~WinSemaphoreGuard() {
    if (locked_) {
        sem_.release(1);
    }
}

} // namespace oschat::win_shm
