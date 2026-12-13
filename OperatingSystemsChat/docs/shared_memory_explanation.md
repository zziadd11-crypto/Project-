# Shared Memory Explanation (System 2)

## 1. What Is Shared Memory?
Each process in Linux normally has an isolated virtual address space enforced by the MMU (Memory Management Unit). **POSIX Shared Memory** creates a memory-backed object in `/dev/shm` and maps the **exact same physical RAM pages** into multiple independent processes simultaneously via `mmap(..., MAP_SHARED, ...)`.

## 2. POSIX System Calls Used (`SharedMemoryChat/ipc/shm_chat_manager.cpp`)
1. `shm_open(name, O_CREAT | O_RDWR, 0666)` — creates or opens a shared memory object in `/dev/shm`.
2. `fstat()` + `ftruncate(fd, sizeof(SharedChatBuffer))` — sets the size of the shared memory segment on creation.
3. `mmap(nullptr, sizeof(SharedChatBuffer), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)` — maps the kernel object into the process's virtual address space (`MAP_SHARED` ensures writes are immediately visible to all other mapped processes).
4. `munmap(buffer_, sizeof(SharedChatBuffer))` + `close(shmFd_)` — detaches the mapping when the process leaves.
5. `shm_unlink(shmName)` — removes the shared memory object name from `/dev/shm` when the **last active process** exits cleanly.

## 3. Why Fixed-Size POD Structs Are Mandatory
In `SharedMemoryChat/common/shm_protocol.hpp`, `SharedChatBuffer` uses only fixed-size arrays (`char sender[32]`, `char text[512]`, `ShmMessage messages[128]`) and integer types (`uint64_t`, `int32_t`).
- **Why not `std::string` or pointers?** `std::string` allocates heap memory at a process-private virtual address (`0x55a1...`). That pointer is invalid or points to garbage in Process B's virtual address space! Fixed-size POD structs reside 100% inside the mapped shared RAM pages.

## 4. Circular Ring Buffer & Crash Resilience
- `nextSeqId` increments monotonically on every message (`messages[(nextSeqId - 1) % 128]`).
- Each process tracks `lastSeenSeq_` locally so multiple independent readers can consume messages at their own pace without erasing them for other peers.
- `pruneDeadParticipantsLocked()` uses `kill(pid, 0)` to detect crashed processes (`ESRCH`) and reclaim their participant slots automatically.
