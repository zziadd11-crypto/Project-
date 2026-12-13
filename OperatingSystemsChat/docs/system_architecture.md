# System Architecture

## 1. System 1 — Network Chat (Client-Server TCP Sockets + Multithreading)

```text
+-----------------------+         TCP/IP (4-byte length + Frame)        +-----------------------+
|  Client GUI / CLI #1  | <===========================================> |                       |
|  - GTK+ 3 Main Thread |                                               |   TCP NetworkServer   |
|  - Recv std::thread   |                                               |  - Accept Thread      |
|  - g_idle_add() UI    |                                               |  - clientsMutex_      |
+-----------------------+                                               |  - ClientSession #1   |
                                                                        |    * Reader Thread    |
+-----------------------+         TCP/IP (4-byte length + Frame)        |    * Writer Thread    |
|  Client GUI / CLI #2  | <===========================================> |    * Send Queue + CV  |
|  - GTK+ 3 Main Thread |                                               |  - ClientSession #2   |
|  - Recv std::thread   |                                               |    * Reader Thread    |
+-----------------------+                                               |    * Writer Thread    |
                                                                        +-----------------------+
```

### Key Design Highlights
- **Length-Prefixed Framing**: Every packet is preceded by a 4-byte network-byte-order (`htonl`) length header, eliminating partial TCP read fragmentation bugs.
- **Slow-Client Isolation**: Instead of writing directly to every client inside `broadcast()`, the server pushes serialized frames into each client's bounded `sendQueue` (`std::queue<std::string>`) protected by a per-client `std::mutex` and `std::condition_variable`. Each client's dedicated writer thread handles socket I/O with `SO_SNDTIMEO = 2s`. One stalled client never delays other clients.

---

## 2. System 2 — Shared Memory Chat (POSIX Shared Memory + Semaphores)

```text
+-------------------------+                                       +-------------------------+
|   Independent Process A |                                       |   Independent Process B |
|   (PID 4472)            |                                       |   (PID 4512)            |
|   - GTK+ 3 / CLI Thread |                                       |   - GTK+ 3 / CLI Thread |
|   - Reader Thread       |                                       |   - Reader Thread       |
|     sem_timedwait(ntfA) |                                       |     sem_timedwait(ntfB) |
+------------+------------+                                       +------------+------------+
             |                                                                 |
             |  1. sem_wait(mutexSem)                                          |
             |  2. mmap(MAP_SHARED) R/W                                        |
             |  3. sem_post(mutexSem)                                          |
             v                                                                 v
+---------------------------------------------------------------------------------------------+
|                   Kernel POSIX Shared Memory (/dev/shm/os_chat_shm_v1)                      |
|  SharedChatBuffer (Fixed-size POD struct: magic, activeCount, nextSeqId)                    |
|  - participants[16]: { active, pid, username[32], notifySemName[64] }                       |
|  - messages[128]:    { seqId, timestamp, senderPid, isSystem, sender[32], text[512] }       |
+---------------------------------------------------------------------------------------------+
```

---

## 3. Comparison Between the Two Systems

| Criterion | System 1: Sockets & Multithreading | System 2: Shared Memory & Semaphores |
|---|---|---|
| Scope | Same machine (`127.0.0.1`) OR across computers (LAN/Internet) | Same computer only (requires shared OS kernel RAM) |
| Data Transfer | Kernel TCP/IP stack copies data between user space and socket buffers | Zero-copy RAM mapping (`mmap`) directly into each process's virtual address space |
| Synchronization | `std::mutex` & `std::condition_variable` inside multi-threaded server/client | OS kernel POSIX Named Semaphores (`sem_open`, `sem_wait`, `sem_post`) across processes |
| Failure Isolation | Client crash only closes its TCP socket; server keeps running | Process crash handled via `kill(pid, 0)` dead-slot pruning; `last-out` process calls `shm_unlink` |
