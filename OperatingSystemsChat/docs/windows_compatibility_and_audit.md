# Final Technical Audit & Windows 10/11 Compatibility Report

## 1. Task 1 — Source Code Audit (Existing Linux Implementation)

| Subsystem | Audited Files | Verification Findings |
|---|---|---|
| TCP Sockets & Framing | `NetworkChat/common/protocol.hpp`, `server/network_server.cpp`, `client/network_client.cpp` | Real POSIX TCP sockets (`socket`, `setsockopt(SO_REUSEADDR)`, `bind(INADDR_ANY)`, `listen`, `poll`, `accept`, `connect`, `send`, `recv`). 4-byte `htonl`/`ntohl` length-prefixed frames with `sendAll()`/`recvExact()` loops prevent partial TCP stream fragmentation. `MSG_NOSIGNAL` prevents `SIGPIPE` termination. Non-blocking `connect()` with `poll(..., 3000ms)` prevents hangs on unreachable hosts. |
| Multithreading & Safety | `NetworkChat/server/network_server.cpp`, `client/network_client.cpp` | Uses `std::thread` (`acceptThread_`, per-client `readerThread` & `writerThread`, client `recvThread_`). `clientsMutex_` (`std::mutex`) protects client collection; each `ClientSession` uses an independent bounded `sendQueue` (`std::mutex` + `std::condition_variable`) and `SO_SNDTIMEO = 2s` so one stalled client cannot block others. Clean `shutdown()` + `close()` + `join()` lifecycle. |
| Shared Memory (IPC) | `SharedMemoryChat/common/shm_protocol.hpp`, `ipc/shm_chat_manager.cpp` | Real POSIX `shm_open`, `fstat`, `ftruncate`, `mmap(MAP_SHARED)`, `munmap`, `shm_unlink` backed by `/dev/shm`. Uses strictly fixed-size POD structs (`char[32]`, `char[512]`, `uint64_t`) inside a 128-entry circular ring buffer—zero process-local pointers or `std::string` inside shared RAM. |
| Semaphore Synchronization | `SharedMemoryChat/synchronization/semaphore_lock.hpp`, `semaphore_lock.cpp`, `ipc/shm_chat_manager.cpp` | Real POSIX Named Semaphores (`sem_open`, `sem_wait`, `sem_timedwait`, `sem_post`, `sem_close`, `sem_unlink`). RAII `SemaphoreGuard` prevents lock leaks; per-process notification semaphores eliminate busy-waiting (`sem_timedwait(..., 200ms)`) while keeping shutdown responsive. `pruneDeadParticipantsLocked()` detects crashed PIDs via `kill(pid, 0)`. |
| IPC Cleanup | `SharedMemoryChat/ipc/shm_chat_manager.cpp` | On `leave()`, each process unlinks its notification semaphore and unmaps shared memory; when `activeCount == 0`, the final process calls `shm_unlink()` and `sem_unlink()` on the mutex semaphore. Verified `0` leftover files in `/dev/shm` after `test_shm_chat`. |
| Both GTK+ 3 GUIs | `NetworkChat/gui/network_chat_gui.cpp`, `SharedMemoryChat/gui/shm_chat_gui.cpp` | Functional GTK+ 3 GUIs with all required controls. Background `std::thread`s marshal all UI updates onto the GTK main thread via `g_idle_add()`, avoiding GTK thread-safety violations. |

---

## 2. Task 2 — Windows 10/11 Compatibility Audit & Separated Implementation

### Can the original Linux version compile and run directly on Windows 10/11?
**NO.** It relies on Linux/POSIX-only headers, system calls, and libraries that do not exist natively in Win32/MSVC:

| Linux-Only Dependency | Exact Locations in Linux Codebase | Windows 10/11 Native Equivalent (`WindowsVersion/`) |
|---|---|---|
| `<sys/socket.h>`, `<arpa/inet.h>`, `<netinet/in.h>`, `<netdb.h>`, `<poll.h>`, `<ifaddrs.h>` | `NetworkChat/common/protocol.hpp`, `network_server.cpp`, `network_client.cpp` | `<winsock2.h>`, `<ws2tcpip.h>`, `WSAStartup`/`WSACleanup`, `select()`, `ioctlsocket(FIONBIO)`, `closesocket()`, `SD_BOTH`, `gethostname`+`getaddrinfo`, `-lws2_32` |
| `MSG_NOSIGNAL`, `timeval` for `SO_SNDTIMEO`, `localtime_r` | `protocol.hpp`, `network_server.cpp`, `shm_protocol.hpp` | Windows has no `SIGPIPE`; `SO_SNDTIMEO` takes `DWORD` ms; `localtime_s` |
| `shm_open()`, `ftruncate()`, `mmap()`, `munmap()`, `shm_unlink()`, `<sys/mman.h>` | `SharedMemoryChat/ipc/shm_chat_manager.cpp`, `test_shm_chat.cpp` | `CreateFileMappingA(INVALID_HANDLE_VALUE, ..., PAGE_READWRITE)`, `MapViewOfFile()`, `UnmapViewOfFile()`, `CloseHandle()` |
| `sem_open()`, `sem_wait()`, `sem_timedwait()`, `sem_post()`, `sem_close()`, `sem_unlink()`, `<semaphore.h>` | `SharedMemoryChat/synchronization/semaphore_lock.*`, `shm_chat_manager.cpp` | `CreateSemaphoreA()`, `OpenSemaphoreA()`, `WaitForSingleObject()`, `ReleaseSemaphore()`, `CloseHandle()` |
| `kill(pid, 0)`, `fork()`, `<sys/wait.h>`, `<unistd.h>`, `<fcntl.h>` | `shm_chat_manager.cpp`, `test_shm_chat.cpp` | `OpenProcess(SYNCHRONIZE, ...)` + `WaitForSingleObject(hProc, 0)`, `CreateProcessA()` (for tests) |
| `/dev/shm/...` paths, `-lrt` | `shm_chat_manager.cpp`, `test_shm_chat.cpp`, `run_gui_tests.sh`, `Makefile` | Kernel object namespace `Local\os_chat_shm_v1` (automatic kernel cleanup on last `CloseHandle`) |
| `<gtk/gtk.h>` (`pkg-config gtk+-3.0`), `Xvfb` | `network_chat_gui.cpp`, `shm_chat_gui.cpp`, `run_gui_tests.sh` | Native Win32 GUI (`<windows.h>`, `PostMessageA`, `Segoe UI`) in `WindowsVersion/*_Win/gui/` (or Qt 6 Widgets) |

### Separated Windows Version (`OperatingSystemsChat/WindowsVersion/`)
- Original Linux files were **not modified**.
- Created `OperatingSystemsChat/WindowsVersion/` with `NetworkChat_Win/` (Winsock2 + Win32 GUI) and `SharedMemoryChat_Win/` (`CreateFileMappingA`/`MapViewOfFile` + `CreateSemaphoreA`/`WaitForSingleObject`/`ReleaseSemaphore` + Win32 GUI).
- **Cross-Compilation Verification**: Built all 5 Windows PE32+ x86-64 `.exe` targets via `x86_64-w64-mingw32-g++-posix` (`Makefile.win`) with 0 errors and 0 warnings.
- **Runtime Execution Status on Windows 10/11**: **NOT TESTED** (container OS is Linux; must be executed on real Windows 10/11 hardware to verify runtime behavior).

---

## 3. Task 3 — Two-Computer LAN Network Test Procedure

**Current Status**: **NOT TESTED** (single-container environment lacks a second physical/LAN computer).

### Exact Manual Execution Steps (Two Separate Computers on Same LAN)
1. **Prepare Computer A (Server)**:
   - On Linux: run `cd OperatingSystemsChat && ./bin/network_server 5555` and allow firewall `sudo ufw allow 5555/tcp`. Note the printed LAN IPv4 address (e.g., `192.168.1.42`) or run `hostname -I`.
   - On Windows: run `network_server_win.exe 5555` and allow TCP port `5555` in Windows Defender Firewall (`New-NetFirewallRule -DisplayName "OSChat5555" -Direction Inbound -LocalPort 5555 -Protocol TCP -Action Allow`). Note the printed LAN IP or run `ipconfig`.
2. **Connect Computer B (Client 1) & Computer A/C (Client 2)**:
   - Launch `network_chat_gui` (Linux) or `network_chat_gui_win.exe` (Windows) on Computer B.
   - Enter Username `StudentB`, Server IP `192.168.1.42`, Port `5555`, and click **Connect**.
   - Launch a second client (`StudentA`) on Computer A (or a third PC) connected to the same server IP and port.
3. **Verify Bidirectional & Multi-Client Messaging**:
   - Send a message from `StudentB` -> confirm `StudentA` and `network_server` log receive it with sender name and timestamp.
   - Send a reply from `StudentA` -> confirm `StudentB` receives it immediately.
4. **Verify Disconnection Handling**:
   - Click **Disconnect** (or close window) on `StudentB` -> verify `network_server` logs disconnection and broadcasts `"StudentB left the chat."` without crashing, and `StudentA` remains connected.
