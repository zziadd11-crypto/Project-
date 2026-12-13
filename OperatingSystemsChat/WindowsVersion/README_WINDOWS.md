# Windows 10 / 11 Native Implementation (`WindowsVersion/`)

This directory contains a **completely separate Windows-native C++17 implementation** of both OS chat systems, preserving the original Linux version untouched.

## Windows OS APIs Used
- **System 1 (`NetworkChat_Win/`)**:
  - **Winsock2** (`<winsock2.h>`, `<ws2tcpip.h>`, `ws2_32.lib`): `WSAStartup`, `socket`, `bind`, `listen`, `select`, `accept`, `connect` (with `ioctlsocket(FIONBIO)` timeout), `send`, `recv`, `shutdown`, `closesocket`, `WSACleanup`.
  - **Multithreading**: C++17 `std::thread`, `std::mutex`, `std::condition_variable`.
  - **GUI**: Native Win32 API (`<windows.h>`) with `PostMessageA()` thread-safe UI dispatch (zero external GUI runtime DLLs required; optionally portable to Qt 6 Widgets).
- **System 2 (`SharedMemoryChat_Win/`)**:
  - **Windows Shared Memory**: `CreateFileMappingA(INVALID_HANDLE_VALUE, ..., PAGE_READWRITE, ...)` + `MapViewOfFile(FILE_MAP_ALL_ACCESS)` + `UnmapViewOfFile()`.
  - **Windows Semaphores**: `CreateSemaphoreA()`, `OpenSemaphoreA()`, `WaitForSingleObject()`, `ReleaseSemaphore()`, `CloseHandle()`.
  - **GUI**: Native Win32 API (`<windows.h>`) with `PostMessageA()`.

---

## Build Instructions on Windows 10 / 11

### Option 1: CMake + Visual Studio / MSVC (PowerShell or x64 Native Tools CMD)
```powershell
cd OperatingSystemsChat\WindowsVersion
cmake -S . -B build_win
cmake --build build_win --config Release
```

### Option 2: MinGW-w64 (MSYS2 UCRT64 / MinGW64)
```powershell
cd OperatingSystemsChat\WindowsVersion
mingw32-make -f Makefile.win CXX=g++ all
```

### Option 3: Cross-Compile from Linux (for verification only)
```bash
cd OperatingSystemsChat/WindowsVersion
make -f Makefile.win all
```

---

## Execution on Windows 10 / 11
- **System 1**:
  1. Run `network_server_win.exe 5555` (allow Windows Defender Firewall prompt if asked, or open TCP port `5555`).
  2. Launch `network_chat_gui_win.exe` twice (on the same PC via `127.0.0.1` or from another Windows PC via `ipconfig` LAN IPv4 address).
- **System 2**:
  1. Launch `shm_chat_gui_win.exe` twice on the **same Windows machine**.
  2. Click **Join / Connect** in both windows and exchange messages via `Local\os_chat_shm_v1`.

> **Important Audit Note**: Windows `.exe` binaries were cross-compiled cleanly using `x86_64-w64-mingw32-g++-posix` on Linux, **NOT executed on Windows 10/11** inside this container. Runtime execution on Windows 10/11 must be verified on a real Windows machine before final submission.
