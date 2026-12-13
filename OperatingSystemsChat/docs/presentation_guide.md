# University Presentation & Viva Preparation Guide

## Part 1: Complete Presentation Structure (14 Sections)

1. **Project Introduction**: An Operating Systems project built in C++17 by a 5-student team comparing two fundamental OS communication paradigms: Network Sockets + Multithreading vs. Shared Memory + Semaphores.
2. **Project Objectives**: Implement real kernel-level communication in both systems, protect shared state safely, build responsive GTK+ 3 GUIs for each, verify via automated multi-process/multithreaded tests, and document every OS concept.
3. **Overview of the Two Chat Systems**: System 1 (`NetworkChat`) connects clients over TCP/IP across the same or different machines; System 2 (`SharedMemoryChat`) connects independent local processes via kernel RAM (`mmap`) and POSIX semaphores.
4. **Client-Server Architecture (System 1)**: Central `network_server` accepts TCP connections on `0.0.0.0:5555` and broadcasts chat frames to all connected `network_chat_gui` / CLI clients.
5. **Socket Communication**: `socket()`, `setsockopt(SO_REUSEADDR)`, `bind()`, `listen()`, `accept()`, `connect()`, `send()`, `recv()`, plus 4-byte length-prefixed framing (`htonl`/`ntohl`).
6. **Multithreading**: `std::thread` for accept loop, per-client reader/writer threads, client receive thread, and async connect; `std::mutex` & `std::condition_variable` for thread safety; `g_idle_add()` for GTK+ 3 UI thread safety.
7. **Inter-Process Communication (IPC)**: Processes have isolated virtual address spaces; IPC allows independent processes to exchange data safely through kernel-managed mechanisms.
8. **Shared Memory (System 2)**: `shm_open()`, `ftruncate()`, `mmap(MAP_SHARED)` mapping a fixed-size POD ring buffer (`SharedChatBuffer`) into `/dev/shm/os_chat_shm_v1`.
9. **Semaphores (System 2)**: Binary mutex semaphore (`/sem_mtx_*`, initial `1`) via RAII `SemaphoreGuard` for mutual exclusion, plus per-process notification semaphores (`/sem_ntf_*`, initial `0`) with `sem_timedwait()` for zero-busy-wait event wakeup.
10. **Differences Between the Two Approaches**: Network scope vs. same-machine scope; socket buffer copy vs. zero-copy mapped RAM; intra-process `std::mutex` vs. inter-process kernel `sem_t*`.
11. **GUI Screenshots**:
    - Network Chat GUI: `docs/screenshots/network_chat_gui.png`
    - Shared Memory Chat GUI: `docs/screenshots/shm_chat_gui.png`
12. **Live Demonstration Plan**:
    - **Demo A (System 1)**: Run `./bin/network_server 5555` in Terminal 1; launch two `./bin/network_chat_gui` windows; connect via `127.0.0.1:5555` (and optionally a second laptop over LAN IP); exchange messages, disconnect one client, show server stays healthy.
    - **Demo B (System 2)**: Launch two `./bin/shm_chat_gui` instances; show `/dev/shm/os_chat_shm_v1` and `/dev/shm/sem.*` in another terminal (`ls -la /dev/shm`); send messages back and forth; close both windows and run `ls -la /dev/shm` again to prove clean unlinking.
    - **Demo C (Automated Tests)**: Run `make test` to show live execution of `test_network_chat`, `test_shm_chat`, and `run_gui_tests.sh`.
13. **Challenges & Solutions**:
    - *TCP partial reads* -> Solved with 4-byte length header + `sendAll()`/`recvExact()` loops.
    - *Slow client stalling broadcast* -> Solved with per-client outbound queues and writer threads + `SO_SNDTIMEO`.
    - *Pointers/`std::string` invalid across processes in shared memory* -> Solved with fixed-size POD `char[]` ring buffer.
    - *GTK+ 3 background thread crashes* -> Solved with `g_idle_add()` UI dispatch.
14. **Conclusion**: Both OS paradigms work reliably when paired with proper framing, mutexes, semaphores, thread lifecycle management, and cleanup.

---

## Part 2: 32 Professor Viva Questions & Answers (English + Arabic)

### 1. What is a Socket?
- **English**: A socket is an OS kernel endpoint for network or inter-process communication, identified by an IP address, protocol (TCP/UDP), and port number.
- **بالعربي**: الـ Socket هو نقطة نهاية (Endpoint) بيوفرها نظام التشغيل عشان البرامج تتواصل عبر الشبكة باستخدام عنوان IP ورقم Port وبروتوكول زي TCP.

### 2. What is the difference between a Server and a Client?
- **English**: The server binds to a known port, listens passively (`listen`/`accept`), and waits for incoming connections. The client actively initiates the connection (`connect`) to the server's IP and port.
- **بالعربي**: الـ Server بيفتح Port ثابت وبيستنى الاتصالات (`listen`/`accept`)، أما الـ Client هو اللي بيبدأ الاتصال (`connect`) بـ IP وبورت السيرفر.

### 3. Why did you use TCP instead of UDP?
- **English**: TCP (`SOCK_STREAM`) guarantees reliable, in-order delivery and detects broken connections, which is critical for a chat system. UDP does not guarantee delivery or order.
- **بالعربي**: استخدمنا TCP لأنه بيضمن وصول الرسائل كاملة وبالترتيب الصحيح وبيكشف انقطاع الاتصال، عكس UDP اللي ممكن يضيع رسائل أو يبدل ترتيبها.

### 4. What does `bind(INADDR_ANY)` do?
- **English**: It binds the server socket to `0.0.0.0`, allowing it to accept connections on localhost (`127.0.0.1`) and all physical/Wi-Fi LAN network interfaces simultaneously.
- **بالعربي**: بيربط السيرفر بكل كروت الشبكة (`0.0.0.0`) عشان يقبل اتصالات من نفس الجهاز (`127.0.0.1`) ومن أي جهاز تاني على الشبكة المحلية (LAN).

### 5. Why do we use `setsockopt(SO_REUSEADDR)`?
- **English**: It lets the server restart immediately on the same port even if previous TCP sockets are still in the `TIME_WAIT` state.
- **بالعربي**: بيسمح للسيرفر إنه يشتغل تاني على نفس الـ Port فوراً بعد قفله بدون ما يستنى انتهاء حالة `TIME_WAIT` في نظام التشغيل.

### 6. Why is Multithreading needed in System 1?
- **English**: `accept()` and `recv()` are blocking system calls. Multithreading lets the server handle multiple clients concurrently and keeps the GUI responsive while receiving messages.
- **بالعربي**: دوال الشبكة زي `accept` و`recv` بتوقف تنفيذ البرنامج (Blocking) لحد ما توصل بيانات؛ الـ Multithreading بيخلي السيرفر يخدم أكتر من عميل في نفس الوقت والواجهة متجمدش.

### 7. What happens if two clients send messages simultaneously?
- **English**: Each client has its own reader thread. When both receive frames at once, `enqueueBroadcast()` synchronizes access to `clients_` using `std::mutex` and places frames into each client's thread-safe queue without data races.
- **بالعربي**: كل عميل له Thread قراءة مستقل؛ لما يبعتوا في نفس اللحظة، الـ `std::mutex` بينظم الدخول لقائمة العملاء والـ Queue عشان الرسائل متدخلش في بعضها أو يحصل Data Race.

### 8. How do you prevent one slow client from blocking all other clients?
- **English**: Each `ClientSession` has its own outbound `sendQueue` and dedicated writer thread with `SO_SNDTIMEO = 2s`, so broadcasting never blocks on another client's slow socket.
- **بالعربي**: لكل عميل Queue خاص وWriter Thread خاص مع مهلة إرسال (`SO_SNDTIMEO`)، فلو عميل بطيء أو مهنج مش بيعطل باقي العملاء نهائياً.

### 9. Why did you add a 4-byte length header before every TCP packet?
- **English**: TCP is a byte stream, not message-delimited; one `recv()` can return half a message or two messages merged together. Reading the 4-byte `htonl` length first guarantees exact message framing.
- **بالعربي**: لأن الـ TCP عبارة عن Stream متصل مش رسائل منفصلة، فممكن `recv` تقرأ نص رسالة أو رسالتين مع بعض؛ وضع 4 بايت للطول في الأول بيضمن قراءة كل رسالة كاملة بالضبط.

### 10. How does the GUI remain thread-safe while receiving messages?
- **English**: GTK+ 3 widgets must only be modified from the main UI thread. Our background receiver thread schedules updates onto the GTK event loop via `g_idle_add()`.
- **بالعربي**: مكتبة GTK+ 3 بتشتغل على الـ Main Thread فقط، فـ الـ Thread الخلفي بيبعت الرسائل للواجهة بأمان عن طريق `g_idle_add()`.

### 11. How can the Network Chat communicate between two different computers?
- **English**: Run the server on Computer A, note its LAN IP (`hostname -I`), allow TCP port `5555` through the firewall, and connect Computer B's client to Computer A's LAN IP and port `5555`.
- **بالعربي**: نشغل السيرفر على الجهاز الأول ونعرف الـ LAN IP بتاعه ونفتح البورت في الـ Firewall، وبعدها الجهاز التاني يتصل بالـ IP ده ونفس البورت من خلال نفس الشبكة.

### 12. What is IPC (Inter-Process Communication)?
- **English**: IPC is the set of OS mechanisms (like shared memory, pipes, message queues, and sockets) that allow independent processes with separate memory spaces to exchange data.
- **بالعربي**: الـ IPC هو مجموعة آليات في نظام التشغيل بتسمح لعمليات مستقلة (Processes) إنها تتبادل البيانات رغم إن ذاكرة كل عملية معزولة عن التانية.

### 13. What is Shared Memory?
- **English**: Shared Memory maps the same physical RAM pages into the virtual address spaces of multiple processes (`shm_open` + `mmap`), making communication nearly instantaneous with zero kernel data copying per message.
- **بالعربي**: الـ Shared Memory بتربط نفس صفحات الذاكرة الحقيقية (RAM) بمساحة العناوين بتاعة أكتر من Process، فبتنقل البيانات بسرعة عالية جداً بدون نسخ متكرر عبر الـ Kernel.

### 14. Why can Shared Memory only be used on the same machine?
- **English**: Because `mmap()` maps physical RAM managed by a single OS kernel; two different computers do not share physical RAM or a unified page table.
- **بالعربي**: لأنها بتعتمد على مشاركة نفس الذاكرة الفعلية (RAM) على نفس الجهاز وتحت نفس الـ Kernel، والأجهزة المختلفة معندهاش RAM مشتركة.

### 15. What do `shm_open()`, `ftruncate()`, and `mmap()` each do?
- **English**: `shm_open()` creates/opens the shared memory file descriptor in `/dev/shm`; `ftruncate()` sets its byte size; `mmap(MAP_SHARED)` maps it into the process's virtual address space as a pointer.
- **بالعربي**: `shm_open` بتنشئ أو تفتح كائن الذاكرة في `/dev/shm`، و`ftruncate` بتحدد حجمه، و`mmap` بتربطه بذاكرة العملية عشان نستخدمه كـ Pointer مباشر.

### 16. Why can't we put `std::string` or `std::vector` inside Shared Memory?
- **English**: They internally store pointers to process-local heap memory. Process B's virtual address space cannot dereference a heap pointer created by Process A. Fixed `char[]` arrays must be used instead.
- **بالعربي**: لأن `std::string` بتخزن Pointers لعناوين في الـ Heap الخاص بكل عملية، والعنوان ده ملوش معنى في العملية التانية، فبنستخدم مصفوفات ثابتة (`char[]`).

### 17. What is a Semaphore?
- **English**: A semaphore is an OS synchronization primitive holding an integer counter manipulated atomically via `sem_wait()` (decrement/block if 0) and `sem_post()` (increment/wake).
- **بالعربي**: الـ Semaphore هو أداة تزامن في نظام التشغيل فيها عداد صحيح بيتحكم في دخول العمليات عبر عمليتين ذريتين: `sem_wait` (تنقص أو توقف العملية لو صفر) و`sem_post` (تزود وتصحّي عملية منتظرة).

### 18. Why do we need synchronization in Shared Memory?
- **English**: Because multiple processes access the exact same memory addresses simultaneously; without synchronization, concurrent writes cause race conditions and corrupted/incomplete messages.
- **بالعربي**: لأن العمليات بتقرأ وتكتب في نفس عنوان الذاكرة في نفس الوقت، وبدون تزامن هتحصل Race Conditions والرسائل هتتلف أو تتداخل.

### 19. What is a Race Condition?
- **English**: A bug where the output depends on the unpredictable scheduling timing of concurrent threads or processes accessing shared data without mutual exclusion (e.g., two processes overwriting the same ring buffer slot).
- **بالعربي**: خطأ بيحصل لما عمليتين أو Thread-ين يغيروا نفس البيانات المشتركة في نفس الوقت فتعتمد النتيجة على توقيت التنفيذ العشوائي وتضيع أو تتلف البيانات.

### 20. What is a Deadlock?
- **English**: A state where two or more processes/threads wait forever for resources held by each other (mutual exclusion, hold-and-wait, no preemption, circular wait).
- **بالعربي**: حالة بتقف فيها عمليتين أو أكتر للأبد لأن كل واحدة مستنية مورد ماسكاه التانية ومحدش بيقدر يكمل.

### 21. How did you prevent Deadlocks in System 2?
- **English**: We acquire only one mutex semaphore (`semMutex`) at a time using RAII `SemaphoreGuard`, release it before waiting on `myNotifySem`, and `sem_post()` never blocks.
- **بالعربي**: بنقفل Semaphore واحد بس (`semMutex`) في نفس الوقت باستخدام RAII `SemaphoreGuard` وبنسيبه قبل الانتظار على إشعار الرسائل، و`sem_post` لا تسبب توقف أبداً.

### 22. Why didn't you just use `sleep()` or a `while` loop to check Shared Memory?
- **English**: Polling with `while` wastes 100% CPU, `sleep()` introduces unnecessary delay, and neither provides mutual exclusion against concurrent writes. Semaphores block cleanly in the kernel and enforce mutual exclusion.
- **بالعربي**: الـ `while` الفاضية بتستهلك 100% من المعالج و`sleep` بتبطئ الاستجابة ومش بتمنع تداخل الكتابة، أما الـ Semaphore بيوقف العملية في الـ Kernel بدون استهلاك CPU وبيحمي الذاكرة.

### 23. What is the difference between a Mutex and a Semaphore?
- **English**: A mutex enforces strict ownership (only the thread that locked it unlocks it) mainly for mutual exclusion within/across threads. A semaphore is a signaling & counting mechanism where one process can `sem_post()` to wake another process.
- **بالعربي**: الـ Mutex بيستخدم لقفل المنطقة الحرجة وله مالك واحد بيفكه، أما الـ Semaphore ممكن يستخدم للحماية (Binary) أو للإشعار والعدّ بين عمليات مستقلة (واحدة تعمل `wait` والتانية تعمل `post`).

### 24. How do you clean up Shared Memory and Semaphores when processes exit?
- **English**: Each process calls `munmap()`, `close()`, and unlinks its own notification semaphore. When `activeCount` reaches `0`, the last exiting process calls `shm_unlink()` and `sem_unlink()` on the mutex semaphore.
- **بالعربي**: كل عملية بتعمل `munmap` و`close` وبتمسح الـ Semaphore الخاص بيها، ولما آخر عملية تخرج والعداد يوصل صفر بتمسح ملف الـ Shared Memory والـ Mutex Semaphore من `/dev/shm`.

### 25. What happens if one Shared Memory process crashes unexpectedly (`kill -9`)?
- **English**: On the next join/leave/check, `pruneDeadParticipantsLocked()` calls `kill(pid, 0)`. If `errno == ESRCH`, the OS confirms that PID no longer exists and reclaims its slot safely.
- **بالعربي**: لو عملية وقعت فجأة، العمليات الباقية بتفحص الـ PID بتاعها بـ `kill(pid, 0)`، ولو مش موجود (`ESRCH`) بتمسح مكانها تلقائياً عشان الجدول ميتعطلش.

### 26. What is the difference between `sem_close()` and `sem_unlink()`?
- **English**: `sem_close()` closes the current process's descriptor for the semaphore, while `sem_unlink()` removes its global name from `/dev/shm` so no leftover object remains after all processes close it.
- **بالعربي**: `sem_close` بتقفل وصول العملية الحالية للـ Semaphore فقط، أما `sem_unlink` فبتحذف اسمه من النظام (`/dev/shm`) بعد ما الكل يقفله.

### 27. What is a Process vs. a Thread?
- **English**: A process has its own isolated virtual address space and OS resources (used in System 2). Threads share the same process memory space and file descriptors (used in System 1).
- **بالعربي**: الـ Process لها ذاكرة معزولة خاصة بيها (زي نظام 2)، أما الـ Threads فبتتشارك نفس مساحة الذاكرة جوه نفس الـ Process (زي نظام 1).

### 28. What is `SIGPIPE` and why did you ignore it / use `MSG_NOSIGNAL`?
- **English**: Writing to a closed TCP socket triggers `SIGPIPE`, which kills a Linux process by default. Using `MSG_NOSIGNAL` returns `-1` (`EPIPE`) cleanly so the server disconnects only that client instead of crashing.
- **بالعربي**: الكتابة على Socket اتقفل بتبعت إشارة `SIGPIPE` اللي ممكن تقفل السيرفر؛ استخدام `MSG_NOSIGNAL` بيخلّي الدالة ترجع خطأ آمن فنفصل العميل ده بس والسيرفر يكمل شغله.

### 29. How does `NetworkServer` know when to stop `accept()` cleanly?
- **English**: `acceptLoop()` uses `poll()` with a 200ms timeout and checks `running_`, plus `stop()` calls `shutdown(listenFd_, SHUT_RDWR)` so the accept thread exits immediately without hanging.
- **بالعربي**: الـ `acceptLoop` بتستخدم `poll` بمهلة 200ms مع فحص `running_` وعند الإيقاف بنقفل الـ Socket بـ `shutdown` فـ الـ Thread بيخرج فوراً وبأمان.

### 30. What is the circular ring buffer in `SharedChatBuffer`?
- **English**: A fixed array of 128 `ShmMessage` slots indexed by `(seqId - 1) % 128`, allowing continuous chat history without overflowing fixed shared memory.
- **بالعربي**: مصفوفة دائرية من 128 رسالة بتتلف باستخدام باقي القسمة `% 128` عشان تخزن أحدث الرسائل باستمرار جوه حجم ذاكرة ثابت.

### 31. Which system is faster on the same machine, and why?
- **English**: Shared Memory (System 2) is faster on the same machine because processes read/write directly to shared RAM pages via `mmap` without passing data through the TCP/IP network stack.
- **بالعربي**: نظام الـ Shared Memory أسرع على نفس الجهاز لأنه بيقرأ ويكتب مباشرة في الـ RAM المشتركة بدون المرور بطبقات الـ TCP/IP والنسخ المتكرر في الـ Kernel.

### 32. When MUST you use Sockets instead of Shared Memory?
- **English**: Whenever users are on different physical computers across a network (LAN/Internet), because Shared Memory cannot cross machine boundaries.
- **بالعربي**: لما المستخدمين يكونوا على أجهزة كمبيوتر مختلفة عبر الشبكة، لأن الـ Shared Memory بتشتغل على نفس الجهاز فقط.
