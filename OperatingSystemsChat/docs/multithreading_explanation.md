# Multithreading Explanation (System 1)

## 1. Why Multithreading Is Essential
Network I/O calls like `accept()` and `recv()` are blocking. Without threads:
- A single-threaded server could only talk to one client at a time.
- A single-threaded GUI would freeze the window completely while waiting for incoming messages.

## 2. Threading Architecture
### Server Threads (`NetworkServer`)
1. **Accept Thread (`acceptThread_`)**: Polls the listening socket and spawns a `ClientSession` for every accepted client.
2. **Per-Client Reader Thread (`handleClientReader`)**: Continuously calls `recvFrame()` for that client. When a message arrives, it calls `enqueueBroadcast()`.
3. **Per-Client Writer Thread (`handleClientWriter`)**: Waits on `session->sendCv` (`std::condition_variable`) and sends queued frames from `session->sendQueue`.
   - **Slow-Client Protection**: Because `enqueueBroadcast()` only pushes strings into memory queues under brief locks, a slow or frozen client only stalls its own `writerThread` (up to `SO_SNDTIMEO = 2s`) and never blocks delivery to other clients.

### Client & GUI Threads (`NetworkClient` + `network_chat_gui.cpp`)
1. **GTK+ 3 Main Thread**: Handles window rendering, button clicks, and text input.
2. **Connect Worker Thread (`connectThread`)**: Runs `connectToServer()` asynchronously so unreachable IPs never freeze the window.
3. **Receiver Thread (`recvThread_`)**: Continuously reads incoming TCP frames and schedules UI updates onto the GTK main thread via `g_idle_add()` (since GTK widgets are not thread-safe from background threads).

## 3. Safe Synchronization & Cleanup
- `clientsMutex_` (`std::mutex`) protects the active `clients_` vector.
- Per-client `sendMutex` (`std::mutex`) protects each client's outbound queue.
- On `stop()` or `disconnect()`, sockets are closed via `shutdown(fd, SHUT_RDWR)` + `close(fd)`, condition variables are notified via `notify_all()`, and every `joinable()` thread is cleanly joined (`join()`) before exit.
