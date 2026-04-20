# 🔥 Phoenix — Anonymous Encrypted Chat

A terminal-based anonymous chat system where users communicate using temporary
session codes. No login, no persistent identity, no database. All messages are
end-to-end encrypted — the server never sees plaintext.

---

## 📁 Project Structure

```
Phoenix/
├── Makefile                        # Build system
├── README.md                       # This file
├── deps/                           # Locally extracted dev headers/libs
│   └── usr/
│       ├── include/
│       │   ├── boost/              # Boost.Asio headers
│       │   └── sodium.h            # libsodium headers
│       └── lib/x86_64-linux-gnu/   # libsodium + boost_system libs
├── build/                          # Compiled binaries (after make)
│   ├── phoenix_server
│   └── phoenix
└── src/
    ├── common/
    │   ├── protocol.hpp            # Message framing & JSON serialization
    │   ├── crypto.hpp              # libsodium wrapper declarations
    │   └── crypto.cpp              # libsodium wrapper implementation
    ├── server/
    │   └── server.cpp              # Relay server (async, multi-client)
    └── client/
        └── client.cpp              # CLI client (async, encrypted)
```

---

## 🔧 Prerequisites

- **g++** with C++17 support (g++ 7+ or clang++ 5+)
- **Boost.Asio** headers (included in `deps/`)
- **libsodium** runtime library (`libsodium23`)

The `deps/` directory contains locally extracted development headers and static
libraries, so no system-wide installation of dev packages is required.

---

## 🏗️ Build Instructions (Linux)

```bash
cd Phoenix

# Build everything (server + client)
make

# Or build individually
make server
make client

# Clean
make clean
```

---

## 🚀 How to Run

### 1. Start the Server

```bash
# Default port 9090
LD_LIBRARY_PATH=deps/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH ./build/phoenix_server

# Custom port
LD_LIBRARY_PATH=deps/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH ./build/phoenix_server 8888
```

### 2. Create a Room (Terminal 1)

```bash
LD_LIBRARY_PATH=deps/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH ./build/phoenix create

# With custom host/port
LD_LIBRARY_PATH=deps/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH ./build/phoenix create 127.0.0.1 9090
```

You'll see output like:
```
  [*] Connected to server at 127.0.0.1:9090

  ╔══════════════════════════════════════╗
  ║  Room created! Share this code with others:  ║
  ╚══════════════════════════════════════╝

    >>> A9X2PQ <<<

  [*] Waiting for others to join...
```

### 3. Join the Room (Terminal 2)

```bash
LD_LIBRARY_PATH=deps/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH ./build/phoenix join A9X2PQ
```

### 4. Chat!

Once both clients are connected, type messages and press Enter. Messages are
encrypted before sending and decrypted on receipt. The server never sees
plaintext.

Press **Ctrl+C** to exit.

---

## 🔐 Encryption Flow

Phoenix uses **libsodium** for all cryptographic operations:

```
┌──────────┐         ┌──────────┐         ┌──────────┐
│ Client A │         │  Server  │         │ Client B │
│ (Creator)│         │ (Relay)  │         │ (Joiner) │
└────┬─────┘         └────┬─────┘         └────┬─────┘
     │                    │                    │
     │  1. create + pkA   │                    │
     │───────────────────>│                    │
     │  2. created(CODE)  │                    │
     │<───────────────────│                    │
     │                    │  3. join + pkB     │
     │                    │<───────────────────│
     │                    │  4. joined(CODE)   │
     │                    │───────────────────>│
     │  5. user_joined    │                    │
     │     + pkB          │  6. pubkey(pkA)    │
     │<───────────────────│───────────────────>│
     │                    │                    │
     │  7. room_key       │                    │
     │  (encrypted for B  │                    │
     │   via crypto_box)  │                    │
     │───────────────────>│  8. room_key       │
     │                    │  (forwarded)       │
     │                    │───────────────────>│
     │                    │                    │
     │  ═══ Chat Phase (all messages use crypto_secretbox) ═══
     │                    │                    │
     │  9. msg(encrypted) │                    │
     │───────────────────>│  10. msg(encrypted)│
     │                    │───────────────────>│
     │                    │  11. msg(encrypted)│
     │  12. msg(encrypted)│<───────────────────│
     │<───────────────────│                    │
```

### Key Details

| Operation | Algorithm | Purpose |
|---|---|---|
| Key pairs | X25519 (`crypto_box_keypair`) | Asymmetric key exchange |
| Room key exchange | XSalsa20-Poly1305 (`crypto_box_easy`) | Securely transmit symmetric key |
| Message encryption | XSalsa20-Poly1305 (`crypto_secretbox_easy`) | Symmetric E2E encryption |
| Nonces | 24-byte random (`randombytes_buf`) | Unique per encryption operation |
| Encoding | URL-safe Base64 (no padding) | Wire-safe binary transport |

### What the Server Sees

The server acts purely as a relay. It sees:
- ✅ Room codes (plaintext)
- ✅ Session IDs (generated by server)
- ✅ Public keys (by design — these are public)
- ❌ **Never** message contents (all payloads are encrypted ciphertext)
- ❌ **Never** the room symmetric key (encrypted with crypto_box)

---

## 🌐 Networking Flow

1. **Protocol**: TCP with length-prefixed JSON framing
   - Each message: `[4 bytes big-endian length][JSON payload]`
   - JSON is always a flat object with string values

2. **Async I/O**: All networking uses `boost::asio` async APIs
   - Server: `async_accept` → `async_read` → `async_write`
   - Client: `async_connect` + concurrent `async_read` (socket) + `async_read_until` (stdin)

3. **Message types**:
   | Type | Direction | Purpose |
   |---|---|---|
   | `create` | Client → Server | Create a new room |
   | `join` | Client → Server | Join existing room |
   | `msg` | Client → Server | Send encrypted message |
   | `room_key` | Client → Server → Client | Key exchange |
   | `created` | Server → Client | Room creation confirmed |
   | `joined` | Server → Client | Join confirmed |
   | `user_joined` | Server → Client | New member notification |
   | `user_left` | Server → Client | Member departure notification |
   | `message` | Server → Client | Relayed encrypted message |
   | `pubkey` | Server → Client | Public key of room member |
   | `error` | Server → Client | Error notification |

4. **Concurrency**: The server handles multiple clients via Boost.Asio's
   event loop. Write operations are serialized per-session using a queue
   protected by a mutex.

---

## ⚠️ Limitations (MVP)

- No persistent storage — rooms exist only in memory
- No reconnection support — if disconnected, rejoin with a new session
- Room key is generated by the creator and shared with joiners
- No message history — only real-time messaging
- Single server instance (no clustering)

---

## 📝 License

MIT
