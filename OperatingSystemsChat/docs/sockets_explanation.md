# Sockets Explanation (System 1)

## 1. Protocol Choice: TCP (`SOCK_STREAM`)
We use **TCP (Transmission Control Protocol)** over IPv4 (`AF_INET`, `SOCK_STREAM`) because chat applications require:
- **Reliable delivery**: No lost messages.
- **In-order delivery**: Messages arrive in the exact order sent.
- **Connection state**: Immediate awareness when a peer connects or disconnects.

## 2. Socket Lifecycle in Our Code
### Server (`NetworkChat/server/network_server.cpp`)
1. `socket(AF_INET, SOCK_STREAM, 0)` — allocates a kernel socket descriptor.
2. `setsockopt(SO_REUSEADDR)` — allows rapid server restart without waiting for `TIME_WAIT` expiration.
3. `bind(INADDR_ANY, port)` — binds to `0.0.0.0`, accepting both loopback (`127.0.0.1`) and LAN interface connections.
4. `listen(fd, 32)` — marks the socket passive with a pending connection backlog of 32.
5. `poll()` + `accept()` — waits with a 200ms poll timeout so server shutdown is instantaneous and clean, then accepts new client sockets.

### Client (`NetworkChat/client/network_client.cpp`)
1. `getaddrinfo()` — resolves IPv4 addresses (`127.0.0.1`, `192.168.1.x`) or hostnames (`localhost`).
2. Non-blocking `connect()` + `poll(..., 3000ms)` + `getsockopt(SO_ERROR)` — prevents the GUI from hanging for minutes if a user enters an unreachable IP address.
3. `sendFrame()` / `recvFrame()` (`NetworkChat/common/protocol.hpp`) — sends a 4-byte `uint32_t` (`htonl`) payload length followed by exact byte loops (`sendAll` / `recvExact`) with `MSG_NOSIGNAL` so broken pipes never crash the process with `SIGPIPE`.

## 3. Same-Machine vs Different-Machine Setup
- **Same Machine**: Run `./bin/network_server 5555` and connect clients to `127.0.0.1:5555`. Packets traverse the OS loopback interface (`lo`).
- **Different Machines (LAN)**: Run `./bin/network_server 5555` on Computer A. Read the LAN IP printed by the server (e.g., `192.168.1.42`), allow TCP port `5555` in Computer A's firewall (`sudo ufw allow 5555/tcp`), and connect Computer B's client to `192.168.1.42:5555`.
