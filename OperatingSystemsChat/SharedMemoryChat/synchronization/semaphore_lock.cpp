#include "semaphore_lock.hpp"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <time.h>

namespace oschat::shm {

NamedSemaphore::~NamedSemaphore() {
    close();
}

bool NamedSemaphore::openOrCreate(const std::string& name, unsigned int initialValue, std::string& errorOut) {
    close();
    sem_t* s = ::sem_open(name.c_str(), O_CREAT, 0666, initialValue);
    if (s == SEM_FAILED) {
        errorOut = std::string("sem_open(") + name + ") failed: " + std::strerror(errno);
        return false;
    }
    name_ = name;
    sem_ = s;
    return true;
}

bool NamedSemaphore::openExisting(const std::string& name, std::string& errorOut) {
    close();
    sem_t* s = ::sem_open(name.c_str(), 0);
    if (s == SEM_FAILED) {
        errorOut = std::string("sem_open existing(") + name + ") failed: " + std::strerror(errno);
        return false;
    }
    name_ = name;
    sem_ = s;
    return true;
}

bool NamedSemaphore::wait() {
    if (!isOpen()) return false;
    while (::sem_wait(sem_) == -1) {
        if (errno == EINTR) continue;
        return false;
    }
    return true;
}

bool NamedSemaphore::timedWaitMs(int timeoutMs) {
    if (!isOpen()) return false;
    struct timespec ts{};
    if (::clock_gettime(CLOCK_REALTIME, &ts) == -1) {
        return false;
    }
    long addNs = static_cast<long>(timeoutMs) * 1000000L;
    ts.tv_sec += addNs / 1000000000L;
    ts.tv_nsec += addNs % 1000000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }

    while (::sem_timedwait(sem_, &ts) == -1) {
        if (errno == EINTR) continue;
        return false; // ETIMEDOUT or error
    }
    return true;
}

bool NamedSemaphore::post() {
    if (!isOpen()) return false;
    return ::sem_post(sem_) == 0;
}

void NamedSemaphore::close() {
    if (isOpen()) {
        ::sem_close(sem_);
        sem_ = SEM_FAILED;
    }
}

void NamedSemaphore::unlink() {
    close();
    if (!name_.empty()) {
        ::sem_unlink(name_.c_str());
    }
}

SemaphoreGuard::SemaphoreGuard(NamedSemaphore& sem) : sem_(sem) {
    locked_ = sem_.wait();
}

SemaphoreGuard::~SemaphoreGuard() {
    if (locked_) {
        sem_.post();
    }
}

} // namespace oschat::shm
