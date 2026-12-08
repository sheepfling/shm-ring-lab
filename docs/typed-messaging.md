# Typed messaging above the ring

The ring copies one complete byte frame in one direction. **The typed endpoint
is an in-process service layer, not a new daemon or a change to the ring ABI.**
Use a request ring and a reply ring for two-way messaging. If you only publish
one-way events, use one ring and an encoder/decoder; no reply ring is needed.

```text
Application value -> encode -> outgoing ring
                                 incoming ring -> decode -> validate -> dispatch
```

## Try it

Build as in [Start Here](start-here.md), adding `-DBUILD_TYPED_EXAMPLES=ON` at configure time. Run a server in one terminal:

```sh
./build/shm_ring_typed serve typed-req typed-reply
```

Wait for `Ready`, then run the client from a second terminal:

```sh
./build/shm_ring_typed call typed-req typed-reply
```

On Windows with a Visual Studio generator, run the same two commands with
`.\build\Release\shm_ring_typed.exe`. The client prints:

```text
pong id=1
total id=2 value=42
```

The server first prints `Rejected unknown kind`. The client deliberately sends
a well-framed message with an unsupported tag, then two valid requests.
The receiver drops only that frame and continues; the malformed request gets
no reply. The client's request-writer close and the server's reply-writer
close let each peer drain its own inbound ring. On POSIX after both processes
exit, use `shm_ring_demo cleanup typed-req` and
`shm_ring_demo cleanup typed-reply`, just as in the quickstart.

## Who owns what?

| Layer | Responsibility |
| --- | --- |
| Ring transport | Bytes, single writer/single reader, bounded waits, FIFO on one ring, peer errors, and drain/close behavior. |
| Message codec | Portable byte order, stable message kind IDs, wire version, exact frame length and per-kind validation. |
| Typed endpoint | Encode/send and receive/decode; report a transport status separately from a rejected message. Holds no ownership of the underlying rings. |
| Service | Choose accepted kinds, correlate replies, dispatch calls, and decide what to do with malformed messages or timeouts. |

[The codec](../examples/typed_messages/protocol.hpp) writes fields explicitly.
The C++ discriminated union is a `std::variant` in memory only; tags do not
depend on the variant's order. Validate the tag and exact payload size before
dispatch. The example uses this intentionally small versioned envelope:

| Offset | Bytes | Field |
| --- | ---: | --- |
| 0 | 2 | Version: 1 |
| 2 | 2 | Kind: 1 Ping, 2 Pong, 3 Add, 4 Total |
| 4 | 4 | Payload length (not including the 16-byte envelope) |
| 8 | 8 | Nonzero correlation ID, echoed in the reply |

All integers are unsigned little-endian. Ping and Pong have no body; Add has
two 32-bit operands; Total has one 64-bit result. Each envelope occupies one
ring slot. The largest example frame is 24 bytes, which includes its header.
Set capacity and maximum payload when you create the ring; the example picks
four 24-byte slots per direction. In a service with more kinds, size for the
largest encoded frame or define an explicit oversized-message policy. The
ring's eight-byte magic is per *mapping*, not part of this message envelope.

Portable envelope bytes do not make the native C++ ring layout compatible
with the Java ring or a different C++ ABI. This demo is a protocol example,
not a new stable public API.

## Ordering and larger messages

- **Correlation is not sequencing.** Correlation says which request a reply
  answers. The example checks two IDs over one reply FIFO. It is not a general
  async RPC client: a real client would track pending calls, bound that table,
  and avoid reusing an ID while a late reply can still arrive.
- **Order is per ring.** Add a per-stream sequence and a stream/session
  identity only if you need gap detection or ordered processing across lanes.
  A timeout alone does not establish that a request wasn't processed.
- **Sharding is routing.** If throughput warrants it, route a key consistently
  to one ring, with one writer/reader on that ring. No global FIFO across
  shards. Moving a key requires a drain or an explicit handoff boundary.
- **Fragmentation and reassembly.** This simple endpoint uses one slot; see the [separate ordered-channel adapter](ordered-channel.md) for large messages. Prefer a larger slot
  for modest oversized messages. A service that genuinely needs fragments
  should negotiate the limit and put message ID, fragment index/count and full
  message length on the wire. Keep assembly on the same shard; validate
  consistent metadata, reject out-of-range or conflicting fragments, and
  bound message bytes, assemblies in flight and their lifetime. Dispatch only
  a fully validated message. A partial send is not atomic and cannot be
  reported as a complete request.

The two runnable CTest targets are `shm_ring_typed_protocol` (wire bytes and
malformed inputs) and `shm_ring_typed_example` (real server and client
processes, including successful traffic after the rejected frame).
