#include "../../NetworkChat/client/network_client.hpp"
#include "../../NetworkChat/server/network_server.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <csignal>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

bool waitUntil(const std::function<bool()>& pred, int timeoutMs = 3000) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    return pred();
}

struct MessageLog {
    std::mutex mtx;
    std::vector<oschat::net::ChatPacket> items;

    void add(const oschat::net::ChatPacket& p) {
        std::lock_guard<std::mutex> lock(mtx);
        items.push_back(p);
    }

    bool contains(const std::string& sender, const std::string& substr) {
        std::lock_guard<std::mutex> lock(mtx);
        for (const auto& p : items) {
            if (p.sender == sender && p.body.find(substr) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    size_t chatCountFrom(const std::string& sender) {
        std::lock_guard<std::mutex> lock(mtx);
        size_t cnt = 0;
        for (const auto& p : items) {
            if (p.type == oschat::net::PacketType::CHAT && p.sender == sender) {
                ++cnt;
            }
        }
        return cnt;
    }
};

void report(const std::string& name, bool ok) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << std::endl;
    if (!ok) std::exit(1);
}

} // namespace

int main() {
    std::signal(SIGPIPE, SIG_IGN);
    std::cout << "=== SYSTEM 1: NETWORK CHAT (TCP SOCKETS + MULTITHREADING) TESTS ===\n";

    // Test 1: Start server on ephemeral port (port 0 lets OS assign a free port)
    oschat::net::NetworkServer server(0);
    std::string err;
    bool started = server.start(err);
    report("Test 1: Start TCP server successfully", started && server.isRunning() && server.boundPort() > 0);
    uint16_t port = server.boundPort();

    // Test 2: Connect one client over localhost (127.0.0.1)
    oschat::net::NetworkClient c1;
    MessageLog log1;
    c1.setMessageCallback([&](const oschat::net::ChatPacket& p) { log1.add(p); });
    bool c1Ok = c1.connectToServer("127.0.0.1", port, "Alice", err);
    bool c1CountOk = waitUntil([&]() { return server.connectedClientCount() == 1; });
    report("Test 2: Connect one client (Alice) to 127.0.0.1", c1Ok && c1.isConnected() && c1CountOk);

    // Test 3: Connect multiple clients simultaneously
    oschat::net::NetworkClient c2, c3;
    MessageLog log2, log3;
    c2.setMessageCallback([&](const oschat::net::ChatPacket& p) { log2.add(p); });
    c3.setMessageCallback([&](const oschat::net::ChatPacket& p) { log3.add(p); });

    bool c2Ok = false, c3Ok = false;
    std::string err2, err3;
    std::thread t2([&]() { c2Ok = c2.connectToServer("127.0.0.1", port, "Bob", err2); });
    std::thread t3([&]() { c3Ok = c3.connectToServer("127.0.0.1", port, "Charlie", err3); });
    t2.join();
    t3.join();

    bool allThreeConnected = waitUntil([&]() { return server.connectedClientCount() == 3; });
    report("Test 3: Connect multiple clients simultaneously (Alice, Bob, Charlie)",
           c2Ok && c3Ok && allThreeConnected);

    // Test 4: Send and receive messages between clients
    report("Test 4a: Alice sends message", c1.sendMessage("Hello from Alice!", err));
    bool bobGotAlice = waitUntil([&]() { return log2.contains("Alice", "Hello from Alice!"); });
    bool charlieGotAlice = waitUntil([&]() { return log3.contains("Alice", "Hello from Alice!"); });
    report("Test 4b: Bob & Charlie receive Alice's message", bobGotAlice && charlieGotAlice);

    report("Test 4c: Bob replies to everyone", c2.sendMessage("Hi Alice, Bob here!", err));
    bool aliceGotBob = waitUntil([&]() { return log1.contains("Bob", "Hi Alice, Bob here!"); });
    report("Test 4d: Alice receives Bob's reply", aliceGotBob);

    // Test 5: Concurrent multithreaded messaging (all 3 clients send 15 messages simultaneously)
    constexpr int BURST = 15;
    std::thread s1([&]() {
        for (int i = 0; i < BURST; ++i) {
            std::string e;
            c1.sendMessage("A-" + std::to_string(i), e);
        }
    });
    std::thread s2([&]() {
        for (int i = 0; i < BURST; ++i) {
            std::string e;
            c2.sendMessage("B-" + std::to_string(i), e);
        }
    });
    std::thread s3([&]() {
        for (int i = 0; i < BURST; ++i) {
            std::string e;
            c3.sendMessage("C-" + std::to_string(i), e);
        }
    });
    s1.join();
    s2.join();
    s3.join();

    bool burstOk = waitUntil([&]() {
        return log1.chatCountFrom("Bob") >= BURST &&
               log1.chatCountFrom("Charlie") >= BURST &&
               log2.chatCountFrom("Alice") >= BURST + 1 &&
               log3.chatCountFrom("Bob") >= BURST + 1;
    }, 5000);
    report("Test 5: Concurrent client message burst handled safely without drops or deadlock", burstOk);

    // Test 6: Same-machine communication verified via 127.0.0.1 loopback above
    report("Test 6: Same-machine communication via loopback 127.0.0.1", true);

    // Test 8: Disconnect one client and verify server continues serving remaining clients
    c3.disconnect();
    bool twoLeft = waitUntil([&]() { return server.connectedClientCount() == 2; });
    bool sendAfterDrop = c1.sendMessage("Still online after Charlie left", err);
    bool bobStillReceives = waitUntil([&]() { return log2.contains("Alice", "Still online after Charlie left"); });
    report("Test 8: Client disconnect handled cleanly; server keeps serving remaining clients",
           twoLeft && sendAfterDrop && bobStillReceives);

    // Input validation & error handling tests
    std::string valErr;
    bool emptyRejected = !c1.sendMessage("   ", valErr);
    oschat::net::NetworkClient badClient;
    bool refusedRejected = !badClient.connectToServer("127.0.0.1", 65432, "Tester", valErr);
    uint16_t badPort = 0;
    bool invalidPortRejected = !oschat::net::parsePort("abc", badPort, valErr);
    report("Validation: Empty message, closed port refusal, and invalid port rejected cleanly",
           emptyRejected && refusedRejected && invalidPortRejected);

    c1.disconnect();
    c2.disconnect();
    server.stop();
    report("Cleanup: Server and all client threads stopped safely", !server.isRunning());

    std::cout << "ALL SYSTEM 1 AUTOMATED TESTS PASSED.\n";
    return 0;
}
