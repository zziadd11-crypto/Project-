# Five-Student Team Distribution & Presentation Roles

All 5 students share architectural knowledge of the full project while owning dedicated subsystems below.

---

## Student 1: Network Server & Socket Programming
- **Responsibilities**: Designing the Client-Server TCP architecture, implementing `socket()`, `bind()`, `listen()`, `accept()`, `poll()` shutdown loop, length-prefixed packet framing, and LAN IP discovery (`getifaddrs`).
- **Source Files**:
  - `NetworkChat/common/protocol.hpp`
  - `NetworkChat/server/network_server.hpp`
  - `NetworkChat/server/network_server.cpp`
  - `NetworkChat/server/server_main.cpp`
- **Main Technical Concepts**: TCP vs UDP, `AF_INET` & `SOCK_STREAM`, `INADDR_ANY` (`0.0.0.0`), `SO_REUSEADDR`, byte ordering (`htonl`/`ntohl`), TCP stream fragmentation & framing.
- **Presentation Talking Points**: Explain how the server binds once to `0.0.0.0:5555` so both `127.0.0.1` and LAN clients connect, and why length-prefixed frames prevent partial-read bugs.
- **Possible Professor Questions & Answers**:
  - *Q: Why did you choose TCP instead of UDP?* -> TCP guarantees ordered, reliable delivery of chat messages and detects client disconnection cleanly.
  - *Q: What happens if `recv()` returns only half of a message?* -> `recvExact()` loops until the full 4-byte length header and exact payload bytes arrive.

---

## Student 2: Network Client & Multithreading
- **Responsibilities**: Implementing the multithreaded TCP client, non-blocking connect timeout, background receiver `std::thread`, server per-client reader/writer threads, mutexes, condition variables, and slow-client isolation.
- **Source Files**:
  - `NetworkChat/client/network_client.hpp`
  - `NetworkChat/client/network_client.cpp`
  - `NetworkChat/client/network_client_cli.cpp`
  - `NetworkChat/server/network_server.cpp` (threading & `sendQueue` synchronization)
- **Main Technical Concepts**: `std::thread`, `std::mutex`, `std::condition_variable`, race conditions on shared `clients_` vector, `SO_SNDTIMEO`, `MSG_NOSIGNAL`, safe `join()` / `shutdown()`.
- **Presentation Talking Points**: Explain how each connected client gets its own reader and writer thread so one slow or disconnected client never blocks other users.
- **Possible Professor Questions & Answers**:
  - *Q: What if two clients send messages at the exact same time?* -> Each reader thread pushes into per-client queues protected by `std::mutex`, so broadcasts are serialized cleanly without data corruption.
  - *Q: How do you avoid hanging when connecting to an offline IP?* -> `NetworkClient` uses `O_NONBLOCK` + `poll(..., 3000ms)` + `getsockopt(SO_ERROR)` to fail cleanly in 3 seconds.

---

## Student 3: Shared Memory Implementation (IPC)
- **Responsibilities**: Designing the fixed-size POD `SharedChatBuffer` ring buffer, implementing `shm_open()`, `ftruncate()`, `mmap(MAP_SHARED)`, `munmap()`, `shm_unlink()`, and dead-PID slot reclamation.
- **Source Files**:
  - `SharedMemoryChat/common/shm_protocol.hpp`
  - `SharedMemoryChat/ipc/shm_chat_manager.hpp`
  - `SharedMemoryChat/ipc/shm_chat_manager.cpp`
  - `SharedMemoryChat/ipc/shm_chat_cli.cpp`
- **Main Technical Concepts**: Virtual vs physical memory, `MAP_SHARED` vs `MAP_PRIVATE`, `/dev/shm` tmpfs, why `std::string` and raw pointers fail across processes, circular buffer sequence IDs.
- **Presentation Talking Points**: Explain how two separate processes (`PID A` and `PID B`) map the same physical RAM pages and exchange messages with zero socket overhead.
- **Possible Professor Questions & Answers**:
  - *Q: Why can't we store `std::string` inside shared memory?* -> `std::string` holds a heap pointer valid only in one process's virtual address space; we use fixed `char[32]` and `char[512]` arrays instead.
  - *Q: Why doesn't shared memory work across two different computers?* -> Shared memory relies on one OS kernel mapping the same physical RAM pages into local processes.

---

## Student 4: Semaphores & Synchronization
- **Responsibilities**: Implementing POSIX Named Semaphores (`sem_open`, `sem_wait`, `sem_timedwait`, `sem_post`, `sem_close`, `sem_unlink`), RAII `SemaphoreGuard`, two-layer mutex + per-slot notification design, and deadlock prevention.
- **Source Files**:
  - `SharedMemoryChat/synchronization/semaphore_lock.hpp`
  - `SharedMemoryChat/synchronization/semaphore_lock.cpp`
  - `SharedMemoryChat/ipc/shm_chat_manager.cpp` (synchronization flow)
- **Main Technical Concepts**: Critical sections, race conditions, mutual exclusion vs signaling semaphores, busy-waiting elimination (`sem_timedwait`), deadlocks, atomic resource cleanup.
- **Presentation Talking Points**: Walk through how `sem_wait(mutexSem)` protects `nextSeqId` and `messages[]`, and how `sem_post(notifySem)` wakes peer processes without polling loops.
- **Possible Professor Questions & Answers**:
  - *Q: Why not use `sleep()` instead of a semaphore?* -> `sleep()` wastes CPU or adds latency and CANNOT prevent race conditions when two processes write simultaneously; semaphores enforce kernel-level mutual exclusion.
  - *Q: How do you guarantee no deadlock happens?* -> Only one mutex semaphore is acquired at a time (`SemaphoreGuard`), `sem_post()` never blocks, and `readerLoop()` releases the mutex before waiting on `myNotifySem`.

---

## Student 5: GUI Development, System Integration & Testing
- **Responsibilities**: Building both native C++ GTK+ 3 GUIs, thread-safe UI dispatch (`g_idle_add`), input validation, `Makefile` & `CMakeLists.txt`, automated C++ unit/multi-process tests, and `Xvfb` GUI integration tests.
- **Source Files**:
  - `NetworkChat/gui/network_chat_gui.cpp`
  - `SharedMemoryChat/gui/shm_chat_gui.cpp`
  - `tests/network_tests/test_network_chat.cpp`
  - `tests/shared_memory_tests/test_shm_chat.cpp`
  - `tests/gui_tests/run_gui_tests.sh`
  - `Makefile`, `build_configuration/CMakeLists.txt`
- **Main Technical Concepts**: Event-driven GUI main loop, GUI thread affinity (`g_idle_add()`), Cairo custom rendering, `fork()` multi-process testing, `Xvfb` verification.
- **Presentation Talking Points**: Show both GUIs side by side, demonstrate responsive non-freezing UIs, and show the automated test suite verifying concurrency and `/dev/shm` cleanup.
- **Possible Professor Questions & Answers**:
  - *Q: Why can't the background thread update `GtkTextBuffer` directly?* -> GTK+ 3 is single-threaded for UI calls; calling GTK functions from a `std::thread` causes race conditions or crashes, so we marshal events onto the GTK main loop using `g_idle_add()`.
  - *Q: How did you verify the shared memory test actually uses two separate processes?* -> `test_shm_chat.cpp` calls `fork()` so the parent and child run in separate OS processes with distinct PIDs and separate `mmap()` virtual address spaces.
