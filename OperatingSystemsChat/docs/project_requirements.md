# Official Project Requirements Traceability

| Requirement | Implementation | Verified By |
|---|---|---|
| Team size: 5 students | `docs/team_distribution.md` | Documentation review |
| Language: C or C++ | C++17 across all modules (`-std=c++17`) | `Makefile` & `CMakeLists.txt` |
| Two independent chat systems | `NetworkChat/` and `SharedMemoryChat/` share zero IPC code | Directory separation & independent binaries |
| System 1: Real TCP Sockets | `socket`, `bind`, `listen`, `accept`, `connect`, `send`, `recv`, `poll` | `NetworkChat/server/*`, `NetworkChat/client/*`, `test_network_chat` |
| System 1: Real Multithreading | `std::thread` (accept, per-client reader & writer, client receiver) + `std::mutex` + `std::condition_variable` | `network_server.cpp`, `network_client.cpp`, `test_network_chat` |
| System 1: Same & Different Machine Support | `INADDR_ANY` bind + LAN IP discovery (`getifaddrs`) + configurable IP/port | `test_network_chat` (same-machine PASS; LAN multi-host documented) |
| System 2: Real Shared Memory | POSIX `shm_open`, `ftruncate`, `mmap(MAP_SHARED)`, `munmap`, `shm_unlink` | `SharedMemoryChat/ipc/shm_chat_manager.cpp`, `test_shm_chat` |
| System 2: Real Synchronization | POSIX Named Semaphores (`sem_open`, `sem_wait`, `sem_timedwait`, `sem_post`, `sem_close`, `sem_unlink`) | `SharedMemoryChat/synchronization/semaphore_lock.cpp`, `test_shm_chat` |
| System 2: Same-Machine Multi-Process | Independent processes sharing `/os_chat_shm_v1` in `/dev/shm` | `test_shm_chat` (`fork()`), `shm_chat_gui` |
| GUI 1: Network Chat GUI | GTK+ 3 (`network_chat_gui.cpp`) with title, username, IP, port, connect/disconnect, status, history, timestamps, clear, send | `run_gui_tests.sh` + screenshot inspection |
| GUI 2: Shared Memory Chat GUI | GTK+ 3 (`shm_chat_gui.cpp`) with title, username, shm name, join/connect, disconnect, status, history, clear, send | `run_gui_tests.sh` + screenshot inspection |
| Resource cleanup & safety | Input validation, non-blocking connect timeout, `MSG_NOSIGNAL`, thread joins, `shm_unlink` & `sem_unlink` | `test_network_chat`, `test_shm_chat` |
