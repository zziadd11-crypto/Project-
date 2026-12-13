# Testing and Verification Report

**Environment Tested**:
- OS Kernel: Linux x86_64 (`Debian 12`, g++ 12.2.0, `-std=c++17`, GTK+ 3.24.38)
- Display Server for GUI Verification: `Xvfb` (`1280x800x24`)
- Build Verification: Both `make all` and `cmake -S build_configuration -B build && cmake --build build` succeeded with **0 errors and 0 warnings**.

---

## System 1 — Network Chat (TCP Sockets + Multithreading)

| Test ID | Description | Status | Observed Result |
|---|---|---|---|
| S1-T1 | Start the TCP server successfully | **PASS** | Server bound `0.0.0.0`, listened cleanly, reported active bound port (`test_network_chat`). |
| S1-T2 | Connect one client (`Alice`) over `127.0.0.1` | **PASS** | TCP handshake + `JOIN` packet succeeded; `connectedClientCount() == 1`. |
| S1-T3 | Connect multiple clients simultaneously (`Alice`, `Bob`, `Charlie`) | **PASS** | Concurrent `std::thread` connections accepted; `connectedClientCount() == 3`. |
| S1-T4 | Send and receive messages between clients | **PASS** | `Alice` -> `Bob` & `Charlie`, and `Bob` -> `Alice` delivered with sender name and timestamp. |
| S1-T5 | Verify concurrent multithreaded handling (3x15 message burst) | **PASS** | All 45 concurrent messages delivered across all clients with zero drops or deadlocks. |
| S1-T6 | Run server and clients on the same machine | **PASS** | Verified via `127.0.0.1` in `test_network_chat` and `network_chat_gui`. |
| S1-T7 | Run server on Computer A and client on Computer B over physical LAN | **NOT TESTED** | Single-container sandbox has no second physical computer. Code binds `0.0.0.0` and supports arbitrary LAN IPs; manual two-laptop test instructions are provided below. |
| S1-T8 | Disconnect a client and verify server continues serving others | **PASS** | `Charlie` disconnected cleanly; `connectedClientCount() == 2` and `Alice` <-> `Bob` continued communicating. |
| S1-T9 | Verify GUI responsiveness & validation | **PASS** | Async connect thread + `g_idle_add()`; empty messages, invalid ports, and closed-port connections rejected cleanly without UI freeze. |

### Manual Verification Procedure for S1-T7 (Two Physical Computers)
1. On **Computer A (Server)**: run `./bin/network_server 5555`, note the printed LAN IP (e.g. `192.168.1.42`), and allow port `5555/tcp` in firewall (`sudo ufw allow 5555/tcp`).
2. On **Computer B (Client)**: ensure Computer B is on the same LAN, launch `./bin/network_chat_gui`, enter `192.168.1.42` in **Server IP**, port `5555`, and click **Connect**.
3. Send messages between Computer A and Computer B and verify real-time delivery in both GUIs.

---

## System 2 — Shared Memory & Semaphores Chat

| Test ID | Description | Status | Observed Result |
|---|---|---|---|
| S2-T1 | Create shared memory object & mutex semaphore | **PASS** | Verified `/dev/shm/os_chat_test_<pid>` and `/dev/shm/sem.sem_mtx_*` creation (`test_shm_chat`). |
| S2-T2 | Launch two independent OS processes (`fork()`) | **PASS** | Parent (ProcessA) and Child (ProcessB) with distinct PIDs attached simultaneously (`activeParticipantCount() == 2`). |
| S2-T3 & T4 | Process A writes message; Process B reads via shared memory | **PASS** | `"Hello via POSIX Shared Memory!"` delivered to Process B via `sem_post` wakeup and `mmap`. |
| S2-T5 | Bidirectional communication (Process B -> Process A) | **PASS** | `"Reply from ProcessB!"` received cleanly by Process A. |
| S2-T6 & T7 | Simultaneous writes (2x20 burst) and message integrity | **PASS** | All 40 concurrent messages arrived intact with zero race conditions or corruption. |
| S2-T8 | Close one process while second process remains active | **PASS** | Process A detached; shared memory remained mapped and Process B continued posting cleanly. |
| S2-T9 | Verify cleanup of shared memory and semaphore objects | **PASS** | After final process left, both `/dev/shm/os_chat_test_*` and `/dev/shm/sem.sem_mtx_*` were unlinked (`stat` returned non-existent). |

---

## GUI Integration Tests (`tests/gui_tests/run_gui_tests.sh`)

| Test ID | Description | Status | Observed Result |
|---|---|---|---|
| GUI-T1 | Two Network Chat GTK+ 3 windows launch & connect concurrently | **PASS** | Verified 2 live X11 windows titled `OS Project — Network Chat` via `xwininfo` under `Xvfb`. |
| GUI-T2 | Network Chat GUIs complete real TCP JOIN handshake | **PASS** | Verified `AliceGUI` and `BobGUI` connections in live `network_server` log. |
| GUI-T3 | Two Shared Memory Chat GTK+ 3 windows attach concurrently | **PASS** | Verified 2 live X11 windows titled `OS Project — Shared Memory Chat` via `xwininfo` under `Xvfb`. |
| GUI-T4 | GUI creates real POSIX shared memory segment in `/dev/shm` | **PASS** | Verified `/dev/shm/os_chat_gui_test_*` existed while GUI windows were attached, and live screenshots confirmed rendered messages. |
