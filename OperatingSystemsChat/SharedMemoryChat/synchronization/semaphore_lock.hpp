#pragma once

#include <semaphore.h>
#include <string>

namespace oschat::shm {

class NamedSemaphore {
public:
    NamedSemaphore() = default;
    ~NamedSemaphore();

    NamedSemaphore(const NamedSemaphore&) = delete;
    NamedSemaphore& operator=(const NamedSemaphore&) = delete;

    bool openOrCreate(const std::string& name, unsigned int initialValue, std::string& errorOut);
    bool openExisting(const std::string& name, std::string& errorOut);
    bool wait();
    bool timedWaitMs(int timeoutMs);
    bool post();
    void close();
    void unlink();

    bool isOpen() const { return sem_ != SEM_FAILED && sem_ != nullptr; }
    const std::string& name() const { return name_; }

private:
    std::string name_;
    sem_t* sem_{SEM_FAILED};
};

// RAII guard guaranteeing sem_post() is always called when leaving scope
class SemaphoreGuard {
public:
    explicit SemaphoreGuard(NamedSemaphore& sem);
    ~SemaphoreGuard();

    SemaphoreGuard(const SemaphoreGuard&) = delete;
    SemaphoreGuard& operator=(const SemaphoreGuard&) = delete;

    bool locked() const { return locked_; }

private:
    NamedSemaphore& sem_;
    bool locked_{false};
};

} // namespace oschat::shm
