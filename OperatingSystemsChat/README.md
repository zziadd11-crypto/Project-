# Operating Systems — Dual Chat System (C++17)

A complete university Operating Systems project (5-student team) implementing **two genuinely independent chat systems** in **C++17** on Linux, each with its own native **GTK+ 3 Graphical User Interface** and CLI runner:

1. **System 1 — Network Chat (`NetworkChat/`)**: Client-Server architecture over **TCP Sockets** (`AF_INET`, `SOCK_STREAM`) with **Multithreading** (`std::thread`, `std::mutex`, `std::condition_variable`). Supports both same-machine (`127.0.0.1`) and multi-computer LAN communication.
2. **System 2 — Shared Memory Chat (`SharedMemoryChat/`)**: Same-machine **Inter-Process Communication (IPC)** using **POSIX Shared Memory** (`shm_open`, `ftruncate`, `mmap`) synchronized with **POSIX Named Semaphores** (`sem_open`, `sem_wait`, `sem_timedwait`, `sem_post`, `sem_close`, `sem_unlink`).

---

## Project Structure

```text
OperatingSystemsChat/
├── Makefile
├── README.md
├── build_configuration/
│   └── CMakeLists.txt
├── NetworkChat/
│   ├── common/protocol.hpp
│   ├── server/network_server.hpp, network_server.cpp, server_main.cpp
│   ├── client/network_client.hpp, network_client.cpp, network_client_cli.cpp
│   └── gui/network_chat_gui.cpp
├── SharedMemoryChat/
│   ├── common/shm_protocol.hpp
│   ├── synchronization/semaphore_lock.hpp, semaphore_lock.cpp
│   ├── ipc/shm_chat_manager.hpp, shm_chat_manager.cpp, shm_chat_cli.cpp
│   └── gui/shm_chat_gui.cpp
├── tests/
│   ├── network_tests/test_network_chat.cpp
│   ├── shared_memory_tests/test_shm_chat.cpp
│   └── gui_tests/run_gui_tests.sh
└── docs/
    ├── project_requirements.md
    ├── system_architecture.md
    ├── sockets_explanation.md
    ├── multithreading_explanation.md
    ├── shared_memory_explanation.md
    ├── semaphores_explanation.md
    ├── testing_report.md
    ├── team_distribution.md
    ├── presentation_guide.md
    └── screenshots/
        ├── network_chat_gui.png
        └── shm_chat_gui.png
```

---

## Prerequisites & Installation (Ubuntu / Debian Linux)

```bash
sudo apt-get update
sudo apt-get install -y g++ make cmake pkg-config libgtk-3-dev
# Optional for headless GUI automated testing:
sudo apt-get install -y xvfb x11-utils
```

---

## Compilation

### Option A: Using Make (Recommended)
```bash
cd OperatingSystemsChat
make all
```
This builds all binaries into `OperatingSystemsChat/bin/`:
- `bin/network_server`
- `bin/network_client_cli`
- `bin/network_chat_gui`
- `bin/shm_chat_cli`
- `bin/shm_chat_gui`
- `bin/test_network_chat`
- `bin/test_shm_chat`

### Option B: Using CMake
```bash
cd OperatingSystemsChat
cmake -S build_configuration -B build
cmake --build build -j4
```

---

## Execution Instructions

### System 1: Network Chat (TCP Sockets + Multithreading)

1. **Start the TCP Server** (Terminal 1):
   ```bash
   ./bin/network_server 5555
   ```
   The server binds to `0.0.0.0:5555` and prints its localhost and LAN IP addresses.

2. **Launch Two or More GUI Clients** (Terminals 2 & 3):
   ```bash
   ./bin/network_chat_gui &
   ./bin/network_chat_gui &
   ```
   - Enter a **Username** (e.g., `Student1`, `Student2`).
   - For **same-machine** testing, keep Server IP = `127.0.0.1` and Port = `5555`.
   - For **different-machine** LAN testing, enter the server laptop's LAN IP (e.g., `192.168.1.42`).
   - Click **Connect**, type a message, and click **Send** (or press Enter).

### System 2: Shared Memory Chat (POSIX Shared Memory + Semaphores)

Launch **two or more independent processes** on the **same computer**:
```bash
./bin/shm_chat_gui &
./bin/shm_chat_gui &
```
- Enter distinct **Usernames** (e.g., `ProcessA`, `ProcessB`).
- Keep the Shared Memory Segment as `/os_chat_shm_v1`.
- Click **Join / Connect** in both windows.
- Send messages back and forth. When all processes click **Disconnect** or close their windows, `/dev/shm/os_chat_shm_v1` and `/dev/shm/sem.sem_mtx_*` are automatically unlinked.

---

## Network Configuration (Two Different Computers on LAN)

1. **Find the Server Machine's LAN IP** on Linux:
   ```bash
   hostname -I
   # or
   ip -4 addr show scope global
   ```
   (On `network_server` startup, the detected LAN IPv4 addresses are also printed automatically.)
2. **Ensure both computers are on the same LAN / Wi-Fi subnet** (or reachable without AP client isolation).
3. **Allow TCP port 5555 through the firewall** (if `ufw` is enabled on the server machine):
   ```bash
   sudo ufw allow 5555/tcp
   ```
4. **Connect from the second computer**: Open `./bin/network_chat_gui`, type the server's LAN IP (e.g. `192.168.1.42`) and port `5555`, then click **Connect**.

---

## Running Automated Tests

```bash
cd OperatingSystemsChat
make test
```
Runs `test_network_chat`, `test_shm_chat` (multi-process `fork()` test), and `tests/gui_tests/run_gui_tests.sh` (GTK+ 3 verification under `Xvfb`).
