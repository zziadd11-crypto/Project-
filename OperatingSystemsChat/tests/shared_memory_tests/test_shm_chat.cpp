#include "../../SharedMemoryChat/ipc/shm_chat_manager.hpp"
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

void report(const std::string& name, bool ok) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << std::endl;
    if (!ok) std::exit(1);
}

bool waitUntil(const std::function<bool()>& pred, int timeoutMs = 4000) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return pred();
}

bool shmFileExists(const std::string& shmName) {
    std::string path = "/dev/shm" + shmName;
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0;
}

bool semFileExists(const std::string& semName) {
    std::string stripped = (!semName.empty() && semName[0] == '/') ? semName.substr(1) : semName;
    std::string path = "/dev/shm/sem." + stripped;
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0;
}

} // namespace

int main() {
    std::cout << "=== SYSTEM 2: SHARED MEMORY & SEMAPHORES IPC TESTS ===\n";

    std::string testShm = "/os_chat_test_" + std::to_string(::getpid());
    std::string mutexSem = oschat::shm::makeMutexSemName(testShm);

    // Ensure clean starting slate
    ::shm_unlink(testShm.c_str());
    ::sem_unlink(mutexSem.c_str());

    // Pipes to coordinate deterministic multi-process steps between Parent (Process A) and Child (Process B)
    int pToC[2]{};
    int cToP[2]{};
    if (::pipe(pToC) != 0 || ::pipe(cToP) != 0) {
        std::cerr << "pipe() failed\n";
        return 1;
    }

    pid_t childPid = ::fork();
    if (childPid < 0) {
        std::cerr << "fork() failed\n";
        return 1;
    }

    if (childPid == 0) {
        // ============================================================
        // CHILD PROCESS (Independent OS Process B, separate memory map)
        // ============================================================
        ::close(pToC[1]);
        ::close(cToP[0]);

        oschat::shm::ShmChatManager procB;
        std::mutex mtx;
        std::vector<oschat::shm::ChatEvent> received;
        procB.setMessageCallback([&](const oschat::shm::ChatEvent& ev) {
            std::lock_guard<std::mutex> lock(mtx);
            received.push_back(ev);
        });

        // Wait for Parent to create shared memory first
        char sig = 0;
        if (::read(pToC[0], &sig, 1) != 1) return 10;

        std::string err;
        if (!procB.join(testShm, "ProcessB", err)) {
            std::cerr << "Child join failed: " << err << "\n";
            return 11;
        }

        // Notify Parent that Process B joined
        char ok = '1';
        ::write(cToP[1], &ok, 1);

        // Wait for Parent to send message
        if (::read(pToC[0], &sig, 1) != 1) return 12;

        bool gotFromA = waitUntil([&]() {
            std::lock_guard<std::mutex> lock(mtx);
            for (const auto& ev : received) {
                if (!ev.isSystem && ev.sender == "ProcessA" && ev.text == "Hello via POSIX Shared Memory!") {
                    return true;
                }
            }
            return false;
        });
        if (!gotFromA) return 13;

        // Send reply in opposite direction (Process B -> Process A)
        if (!procB.sendMessage("Reply from ProcessB!", err)) {
            return 14;
        }
        ::write(cToP[1], &ok, 1);

        // Wait for simultaneous stress-test trigger
        if (::read(pToC[0], &sig, 1) != 1) return 15;
        for (int i = 0; i < 20; ++i) {
            if (!procB.sendMessage("B-BURST-" + std::to_string(i), err)) {
                return 16;
            }
        }

        bool gotAllABurst = waitUntil([&]() {
            std::lock_guard<std::mutex> lock(mtx);
            int count = 0;
            for (const auto& ev : received) {
                if (!ev.isSystem && ev.sender == "ProcessA" && ev.text.rfind("A-BURST-", 0) == 0) {
                    ++count;
                }
            }
            return count == 20;
        }, 5000);
        if (!gotAllABurst) return 17;

        ::write(cToP[1], &ok, 1);

        // Wait for Parent to leave first, verify Child still intact, then Child leaves cleanly
        if (::read(pToC[0], &sig, 1) != 1) return 18;
        if (!procB.sendMessage("ProcessB still alive after ProcessA exited!", err)) {
            return 19;
        }
        procB.leave();
        ::close(pToC[0]);
        ::close(cToP[1]);
        return 0;
    }

    // ============================================================
    // PARENT PROCESS (Independent OS Process A)
    // ============================================================
    ::close(pToC[0]);
    ::close(cToP[1]);

    oschat::shm::ShmChatManager procA;
    std::mutex mtx;
    std::vector<oschat::shm::ChatEvent> received;
    procA.setMessageCallback([&](const oschat::shm::ChatEvent& ev) {
        std::lock_guard<std::mutex> lock(mtx);
        received.push_back(ev);
    });

    // Test 1: Create shared memory object & mutex semaphore
    std::string err;
    bool joinedA = procA.join(testShm, "ProcessA", err);
    report("Test 1: Create POSIX shared memory segment & mutex semaphore",
           joinedA && shmFileExists(testShm) && semFileExists(mutexSem));

    // Signal Child to join as second independent process
    char go = 'G';
    ::write(pToC[1], &go, 1);
    char ack = 0;
    bool childJoined = (::read(cToP[0], &ack, 1) == 1 && ack == '1');
    report("Test 2: Launch two independent processes attached to shared memory",
           childJoined && procA.activeParticipantCount() == 2);

    // Test 3 & 4: Send message from Process A and verify Process B reads it
    bool sentA = procA.sendMessage("Hello via POSIX Shared Memory!", err);
    ::write(pToC[1], &go, 1);
    bool bGotAndReplied = (::read(cToP[0], &ack, 1) == 1 && ack == '1');
    report("Test 3 & 4: Process A writes to shared memory; Process B reads it via semaphore",
           sentA && bGotAndReplied);

    // Test 5: Verify Process A receives Process B's reply
    bool gotReply = waitUntil([&]() {
        std::lock_guard<std::mutex> lock(mtx);
        for (const auto& ev : received) {
            if (!ev.isSystem && ev.sender == "ProcessB" && ev.text == "Reply from ProcessB!") {
                return true;
            }
        }
        return false;
    });
    report("Test 5: Bidirectional IPC (Process A receives Process B reply)", gotReply);

    // Test 6 & 7: Simultaneous multi-process writes (20 messages each concurrently)
    ::write(pToC[1], &go, 1);
    for (int i = 0; i < 20; ++i) {
        if (!procA.sendMessage("A-BURST-" + std::to_string(i), err)) {
            report("Test 6 & 7: Simultaneous write failed", false);
        }
    }
    bool childBurstDone = (::read(cToP[0], &ack, 1) == 1 && ack == '1');
    bool parentGotAllBBurst = waitUntil([&]() {
        std::lock_guard<std::mutex> lock(mtx);
        int count = 0;
        for (const auto& ev : received) {
            if (!ev.isSystem && ev.sender == "ProcessB" && ev.text.rfind("B-BURST-", 0) == 0) {
                ++count;
            }
        }
        return count == 20;
    }, 5000);
    report("Test 6 & 7: Semaphore synchronization preserves 100% message integrity under simultaneous access",
           childBurstDone && parentGotAllBBurst);

    // Test 8: Close Process A while Process B remains active
    procA.leave();
    // Shared memory must remain alive because Process B is still attached!
    bool stillPresentForB = shmFileExists(testShm);
    ::write(pToC[1], &go, 1);

    int status = 0;
    ::waitpid(childPid, &status, 0);
    bool childExitedCleanly = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    report("Test 8: Closing one process leaves shared memory healthy for remaining process",
           stillPresentForB && childExitedCleanly);

    // Test 9: After last process exits, shared memory & mutex semaphore must be completely unlinked
    bool shmCleaned = !shmFileExists(testShm);
    bool semCleaned = !semFileExists(mutexSem);
    report("Test 9: Shared memory and semaphore objects unlinked from /dev/shm on normal shutdown",
           shmCleaned && semCleaned);

    // Validation test: empty message and invalid shm name
    std::string valErr;
    oschat::shm::ShmChatManager badMgr;
    bool badNameRejected = !badMgr.join("no_leading_slash", "Tester", valErr);
    bool emptyMsgRejected = !badMgr.sendMessage("   ", valErr);
    report("Validation: Invalid shm name and detached/empty message rejected",
           badNameRejected && emptyMsgRejected);

    ::close(pToC[1]);
    ::close(cToP[0]);

    std::cout << "ALL SYSTEM 2 AUTOMATED TESTS PASSED.\n";
    return 0;
}
