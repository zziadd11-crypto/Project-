#include "../ipc/win_shm_chat_manager.hpp"
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

void report(const std::string& name, bool ok) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << std::endl;
    if (!ok) std::exit(1);
}

bool waitUntil(const std::function<bool()>& pred, int timeoutMs = 5000) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return pred();
}

int runNormalPeerChild(const std::string& mapName, const std::string& readyEventName, const std::string& goEventName) {
    oschat::win_shm::WinShmChatManager peer;
    std::mutex mtx;
    std::vector<oschat::win_shm::ChatEvent> received;
    peer.setMessageCallback([&](const oschat::win_shm::ChatEvent& ev) {
        std::lock_guard<std::mutex> lock(mtx);
        received.push_back(ev);
    });

    std::string err;
    if (!peer.join(mapName, "PeerChild", err)) {
        std::cerr << "Child join failed: " << err << "\n";
        return 11;
    }

    HANDLE hReady = ::OpenEventA(EVENT_MODIFY_STATE, FALSE, readyEventName.c_str());
    HANDLE hGo = ::OpenEventA(SYNCHRONIZE, FALSE, goEventName.c_str());
    if (!hReady || !hGo) return 12;

    ::SetEvent(hReady);

    // Wait step 1: Parent sent greeting
    ::WaitForSingleObject(hGo, 5000);
    bool gotGreeting = waitUntil([&]() {
        std::lock_guard<std::mutex> lock(mtx);
        for (const auto& ev : received) {
            if (!ev.isSystem && ev.sender == "ParentProc" && ev.text == "Hello from ParentProc") return true;
        }
        return false;
    });
    if (!gotGreeting) return 13;

    if (!peer.sendMessage("Reply from PeerChild", err)) return 14;
    ::SetEvent(hReady);

    // Wait step 2: Simultaneous burst
    ::WaitForSingleObject(hGo, 5000);
    for (int i = 0; i < 20; ++i) {
        if (!peer.sendMessage("CHILD-BURST-" + std::to_string(i), err)) return 15;
    }

    bool gotParentBurst = waitUntil([&]() {
        std::lock_guard<std::mutex> lock(mtx);
        int cnt = 0;
        for (const auto& ev : received) {
            if (!ev.isSystem && ev.sender == "ParentProc" && ev.text.rfind("PARENT-BURST-", 0) == 0) ++cnt;
        }
        return cnt == 20;
    }, 6000);
    if (!gotParentBurst) return 16;

    ::SetEvent(hReady);
    ::WaitForSingleObject(hGo, 5000);

    peer.leave();
    ::CloseHandle(hReady);
    ::CloseHandle(hGo);
    return 0;
}

int runCrashPeerChild(const std::string& mapName,
                      const std::string& readyEventName,
                      bool holdMutexOnCrash) {
    oschat::win_shm::WinShmChatManager crasher;
    std::string err;
    if (!crasher.join(mapName, holdMutexOnCrash ? "MutexCrasher" : "IdleCrasher", err)) {
        return 21;
    }

    if (holdMutexOnCrash) {
        // Acquire native Windows Mutex and inject an incomplete write before hanging
        // so the parent kills this process while it owns the mutex.
        if (!crasher.debugAcquireMutexForCrashTest(err)) {
            return 22;
        }
    }

    HANDLE hReady = ::OpenEventA(EVENT_MODIFY_STATE, FALSE, readyEventName.c_str());
    if (hReady) {
        ::SetEvent(hReady);
        ::CloseHandle(hReady);
    }

    // Sleep until terminated by parent via TerminateProcess()
    ::Sleep(INFINITE);
    return 0;
}

PROCESS_INFORMATION spawnChild(const std::string& args) {
    char exePath[MAX_PATH]{};
    ::GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    std::string cmdLine = "\"" + std::string(exePath) + "\" " + args;
    std::vector<char> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back('\0');

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    BOOL ok = ::CreateProcessA(
        nullptr,
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        0,
        nullptr,
        nullptr,
        &si,
        &pi);
    if (!ok) {
        std::cerr << "CreateProcessA failed: " << ::GetLastError() << "\n";
        std::exit(1);
    }
    return pi;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc >= 5 && std::string(argv[1]) == "--child-normal") {
        return runNormalPeerChild(argv[2], argv[3], argv[4]);
    }
    if (argc >= 4 && std::string(argv[1]) == "--child-crash-idle") {
        return runCrashPeerChild(argv[2], argv[3], false);
    }
    if (argc >= 4 && std::string(argv[1]) == "--child-crash-mutex") {
        return runCrashPeerChild(argv[2], argv[3], true);
    }

    std::cout << "=== WINDOWS SHARED MEMORY & MUTEX RECOVERY TESTS ===\n";

    std::string pidStr = std::to_string(::GetCurrentProcessId());
    std::string mapName = "Local\\os_chat_win_test_" + pidStr;
    std::string readyEvtName = "Local\\os_chat_win_ready_" + pidStr;
    std::string goEvtName = "Local\\os_chat_win_go_" + pidStr;

    HANDLE hReady = ::CreateEventA(nullptr, FALSE, FALSE, readyEvtName.c_str());
    HANDLE hGo = ::CreateEventA(nullptr, FALSE, FALSE, goEvtName.c_str());

    oschat::win_shm::WinShmChatManager parent;
    std::mutex mtx;
    std::vector<oschat::win_shm::ChatEvent> received;
    parent.setMessageCallback([&](const oschat::win_shm::ChatEvent& ev) {
        std::lock_guard<std::mutex> lock(mtx);
        received.push_back(ev);
    });

    std::string err;
    report("Test 1: Parent joins Windows shared memory with WinNamedMutex",
           parent.join(mapName, "ParentProc", err));

    // Spawn normal child process
    PROCESS_INFORMATION piNormal = spawnChild("--child-normal " + mapName + " " + readyEvtName + " " + goEvtName);
    ::WaitForSingleObject(hReady, 5000);
    report("Test 2: Two independent Windows processes attached", parent.activeParticipantCount() == 2);

    report("Test 3a: Parent sends message to Child", parent.sendMessage("Hello from ParentProc", err));
    ::SetEvent(hGo);
    ::WaitForSingleObject(hReady, 5000);

    bool gotChildReply = waitUntil([&]() {
        std::lock_guard<std::mutex> lock(mtx);
        for (const auto& ev : received) {
            if (!ev.isSystem && ev.sender == "PeerChild" && ev.text == "Reply from PeerChild") return true;
        }
        return false;
    });
    report("Test 3b: Normal bidirectional communication verified", gotChildReply);

    // Simultaneous 20-message burst from both processes
    ::SetEvent(hGo);
    for (int i = 0; i < 20; ++i) {
        if (!parent.sendMessage("PARENT-BURST-" + std::to_string(i), err)) {
            report("Test 4: Parent simultaneous burst send", false);
        }
    }
    ::WaitForSingleObject(hReady, 6000);
    bool gotChildBurst = waitUntil([&]() {
        std::lock_guard<std::mutex> lock(mtx);
        int cnt = 0;
        for (const auto& ev : received) {
            if (!ev.isSystem && ev.sender == "PeerChild" && ev.text.rfind("CHILD-BURST-", 0) == 0) ++cnt;
        }
        return cnt == 20;
    }, 6000);
    report("Test 4: Simultaneous multi-process burst (2x20 messages) intact", gotChildBurst);

    // Normal child shutdown
    ::SetEvent(hGo);
    ::WaitForSingleObject(piNormal.hProcess, 5000);
    DWORD normalExitCode = 1;
    ::GetExitCodeProcess(piNormal.hProcess, &normalExitCode);
    ::CloseHandle(piNormal.hThread);
    ::CloseHandle(piNormal.hProcess);
    report("Test 5: Normal child shutdown and slot cleanup",
           normalExitCode == 0 && parent.activeParticipantCount() == 1);

    // Unexpected termination outside mutex
    PROCESS_INFORMATION piIdleCrash = spawnChild("--child-crash-idle " + mapName + " " + readyEvtName);
    ::WaitForSingleObject(hReady, 5000);
    ::TerminateProcess(piIdleCrash.hProcess, 99);
    ::WaitForSingleObject(piIdleCrash.hProcess, 5000);
    ::CloseHandle(piIdleCrash.hThread);
    ::CloseHandle(piIdleCrash.hProcess);
    report("Test 6: Unexpected idle process termination -> dead PID slot reclaimed",
           parent.activeParticipantCount() == 1);

    // Unexpected termination WHILE HOLDING THE WINDOWS MUTEX and mid-write
    PROCESS_INFORMATION piMutexCrash = spawnChild("--child-crash-mutex " + mapName + " " + readyEvtName);
    ::WaitForSingleObject(hReady, 5000);
    ::TerminateProcess(piMutexCrash.hProcess, 77);
    ::WaitForSingleObject(piMutexCrash.hProcess, 5000);
    ::CloseHandle(piMutexCrash.hThread);
    ::CloseHandle(piMutexCrash.hProcess);

    // Now parent acquires mutex -> MUST observe WAIT_ABANDONED, repair dirty writeInProgress/seqId,
    // prune MutexCrasher's dead PID, and deliver a new valid message!
    bool postAfterAbandonedOk = parent.sendMessage("Recovered after WAIT_ABANDONED!", err);
    bool gotRecoveredMsg = waitUntil([&]() {
        std::lock_guard<std::mutex> lock(mtx);
        for (const auto& ev : received) {
            if (ev.text == "CORRUPTED_PARTIAL_WRITE") return false;
            if (!ev.isSystem && ev.text == "Recovered after WAIT_ABANDONED!") return true;
        }
        return false;
    });
    report("Test 7: Termination while holding mutex -> WAIT_ABANDONED handled, queue repaired, messaging continues",
           postAfterAbandonedOk && gotRecoveredMsg && parent.recoveryCount() >= 1 && parent.activeParticipantCount() == 1);

    parent.leave();
    ::CloseHandle(hReady);
    ::CloseHandle(hGo);

    // Verify fresh re-join starts cleanly after all handles were closed (kernel object cleanup)
    oschat::win_shm::WinShmChatManager fresh;
    report("Test 8: Resource cleanup verified (fresh session initializes cleanly)",
           fresh.join(mapName, "FreshProc", err) && fresh.activeParticipantCount() == 1);
    fresh.leave();

    std::cout << "ALL WINDOWS SHARED MEMORY & MUTEX RECOVERY TESTS PASSED.\n";
    return 0;
}
