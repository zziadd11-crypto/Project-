# Semaphores & Synchronization Explanation (System 2)

## 1. Why Semaphores Are Required
Without synchronization, two independent processes writing to `SharedChatBuffer` concurrently cause:
- **Race Conditions**: Both processes read `nextSeqId = 5`, increment it to `6`, and overwrite the exact same `messages[5]` slot (losing one message!).
- **Torn / Corrupted Reads**: A reader reads `messages[i]` while a writer is halfway through copying `text[512]` and updating `seqId`.
- **Initialization Races**: Two processes launching simultaneously might both try to zero-initialize `SharedChatBuffer`.

## 2. How Our Two-Layer Semaphore Design Works (`SharedMemoryChat/synchronization/semaphore_lock.cpp`)

### Layer 1: Binary Mutex Semaphore (`/sem_mtx_<shmName>`, initial value = `1`)
- Created atomically with `sem_open(name, O_CREAT, 0666, 1)`.
- Every critical section (`join`, `sendMessage`, `drainNewMessagesLocked`, `leave`) enters via RAII `SemaphoreGuard` (`sem_wait()` on entry, `sem_post()` on scope exit).
- Guarantees **mutual exclusion**: only one process at a time can read or modify `SharedChatBuffer`—even during initial `ftruncate` and `memset` setup.

### Layer 2: Per-Process Notification Semaphores (`/sem_ntf_<shmName>_<pid>_<slot>`, initial value = `0`)
- Each attached process registers its own named notification semaphore in `participants[slot].notifySemName`.
- **Reader Thread (`readerLoop`)**: Blocks cleanly in the kernel using `sem_timedwait(myNotifySem, 200ms)`—**zero CPU busy-waiting** while keeping shutdown responsive.
- **Writer (`sendMessage`)**: Inside the mutex critical section, after writing the message into `SharedChatBuffer`, calls `sem_post()` on every active participant's notification semaphore, waking all peer processes instantaneously.

## 3. Deadlock & Resource Leak Prevention
- **Strict Single-Lock Ordering**: `sem_post(peerSem)` never blocks, and `readerLoop()` never holds `mutexSem_` while waiting on `myNotifySem_`. Circular wait is impossible, eliminating deadlocks.
- **RAII `SemaphoreGuard`**: Even if an error occurs inside a function, the C++ destructor always executes `sem_post()`.
- **Clean Unlinking**: On `leave()`, each process calls `sem_unlink()` on its notification semaphore; when `activeCount == 0`, the final exiting process calls `shm_unlink()` and `sem_unlink()` on the mutex semaphore so `/dev/shm` remains completely clean.
