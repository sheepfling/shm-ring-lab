# Protocol notes: V1

## Shared layout

Each named session maps one fixed-size region and transports messages in one direction. The beginning contains a magic value (`SHMRING1`), protocol version, native header size, expected mapping size, slot capacity, maximum payload, ring indices/count, writer-closed and failed flags, and writer/reader process IDs. The rest contains `capacity` fixed-width slot headers followed by each slot's reserved payload bytes. Slots contain a 32-bit byte length and copied payload bytes. No pointer, `std::string`, vector, virtual object, or process-local handle is shared.

V1 validates the magic, version, header size, mapping size, limits, and ring indices before use. A version or layout mismatch is rejected; V1 does not migrate data. The structure uses fixed-width fields, but native structure padding is part of the transient ABI and checked with `header_size`. Both processes must use matching architecture/compiler ABI and this protocol implementation. A session is not a file format and is not meant to survive reboot, OS changes, or mixed 32/64-bit participants.

Creation publishes the mapping and named lock with exclusive-create semantics. The creator writes the header while holding that lock and writes the magic value last. Openers retry missing namespace objects and an all-zero initialization marker under a two-second steady-clock deadline; they never inspect mutable ring indices without the process-shared lock. If initialization stops partway through, open fails within the deadline. A possibly published partial namespace is not automatically unlinked, so a new session must use a fresh name until an operator confirms safe cleanup.

On Windows an opener initially maps only the fixed header prefix, validates the declared layout and 64 MiB cap, then maps the exact validated ring size. On POSIX, the opener checks the shared-memory object's actual size against the same cap before mapping it, then validates the header before any slot access. Every operation rechecks immutable layout fields and mutable indices/count under the OS lock before calculating slot addresses.

## Bounds and ownership

- Capacity is 2–4096 messages; each payload is 1–1,048,576 bytes; total mapping size is at most 64 MiB.
- A session has one writer process and one reader process. Role ownership is claimed on first use (or explicitly with `claim_writer` / `claim_reader`) and duplicate roles from another PID receive `role_in_use`. The application contract is one writer thread and one reader thread per direction; thread multiplicity within a single process is not separately identified or supported.
- Shared-memory and synchronization object names are derived from a validated, case-normalized 1–24 character logical name. Create only once; peers open only after the creator has returned from `create`.
- The creator configures capacity and payload size. A writer copies into a free slot while holding the OS lock. A reader copies a complete slot into process-local memory before releasing the lock. No zero-copy lifetime or pointer ownership is implied.
- POSIX mappings are mode `0600`; Windows uses the current logon session's `Local\` namespace and default object security. Use peers under the same user/session identity.

## Ordering, pressure, and close

The ring is FIFO. A successful `send` publishes one complete frame; a successful `receive` returns one whole frame. Empty reads and full writes use a configurable spin followed by a bounded wait. They release the lock between attempts and keep the original steady-clock deadline. There is no unbounded wait API. A zero-byte message is valid. The C++ API accepts a byte span (or the convenience `Message` container). An outgoing message above the configured maximum returns `too_large`; a stored length above the maximum marks the session failed and returns `invalid_frame`.

`close_writer` blocks subsequent writes and preserves already queued frames. The reader drains those frames and then receives `closed`. If a writer exits without closing, a waiting reader eventually gets `timeout`; the protocol has no implicit end-of-stream on process exit.

## Configuring deadline waits

`WaitOptions` belongs to the local handle. The creator and each opener can
choose independently. A duplex endpoint accepts separate outgoing and
incoming policies. Times here are **microseconds**. The operation timeout
remains in **milliseconds**.

```cpp
using namespace shm_ring_lab;
auto owner = Session::create("events", {64, 1024}, {.spin_us = 0});
auto peer = Session::open("events", {.spin_us = 0, .notification = Notification::pipe});
auto policy = peer.wait_options();
```

| Setting | Effect on an empty receive or full send |
|---|---|
| Default `{50, 0}` | Retry for up to 50 us, then use native notifications. |
| `{0, 0}` | Skip spinning and use native notifications immediately. |
| `{0, 0, Notification::pipe}` | Wait on a pipe immediately. |
| `{50, 0, Notification::pipe}` | Spin for up to 50 us, then wait on a pipe. |
| `{50, 0, Notification::poll}` | Spin for up to 50 us, then retry at 1 ms intervals. |
| `{0, 1000}` | Retry at a requested 1 ms interval, like the original polling policy. |

The first value (`spin_us`) is a single budget per call, starting at the
first unsuccessful queue check. For `Notification::automatic` (the default),
a positive `poll_interval_us` selects polling, and zero selects native waits.
Explicit `poll` defaults to 1000 us. `native` and `pipe` reject nonzero
poll intervals. Both durations are unsigned 32-bit integers. A
spin budget longer than the operation timeout can keep a core busy for the
entire call. Try operations, nonpositive deadlines, batch polling and stats
never enter this wait. Startup and acquisition of the OS lock are separate.

The former reserved 32-bit header word records no waiter (0), a native
reader or writer (1 or 2), or a pipe reader or writer (3 or 4). An empty
queue and a full queue cannot coexist. The waiting handle picks how to
sleep. The peer uses the registered backend regardless of its own policy.
Registration takes place under the lock. Publishing, receiving, draining a
batch, closing or failing clears the registration and signals under that
same lock. Timed-out registrations may leave a redundant wake. The caller
always reacquires the lock and rechecks state before accessing a frame.

Linux uses a shared futex for native notifications. On macOS 14.4+ with
a supporting SDK, the
[shared address wait](https://developer.apple.com/documentation/os/os_sync_wait_on_address_flags_t/os_sync_wait_on_address_shared)
also compares the registration before parking. Earlier macOS releases and
builds without those APIs fall back to 1 ms retries after the spin. Windows
uses two named auto-reset events that retain early signals until consumed.
Windows opens both events as part of session setup.

### Pipe notifications

A pipe carries one byte to prompt a queue check. Payloads stay in the ring.
The first change clears the registration, so a burst needs at most one
signal per registration. There are distinct channels for data and space.
All handles can signal a pipe waiter, including a peer using `try_send` or
batch polling. Only a handle configured with `Notification::pipe` waits on
a pipe. `try_stats().wait_calls` counts post-spin wait attempts on this
handle, including polling sleeps, stale signals and timeouts. It excludes
lock acquisition and spin retries.

- Linux and macOS create user-only FIFOs lazily inside
  `/tmp/shuttle-ipc-<effective uid>`. Peers must share this directory and
  the same user. Each process keeps both ends open to avoid EOF and broken
  pipes on peer exit. `Session::remove` unlinks the session FIFOs after
  detachment. The private directory can host other sessions.
- Windows uses local named pipes scoped by session ID, ring name and role.
  Waiting uses overlapped I/O. Processes reuse their connections across
  notifications and release the handles on teardown.

A notification is a hint. A timed-out receive can race publication and a
failed signal cannot undo a committed frame. Keep finite deadlines and
check the queue again on timeout. The library owns the pipe endpoints.
They are internal to deadline waits and have no public event-loop API.
The header size and slot format are unchanged. **Upgrade both processes
together** because earlier peers cannot interpret the new registrations.

## Single-attempt operations

`try_send(bytes)` and `try_receive(max_bytes)` each attempt the OS lock once.
They use the same role checks, validation and copying as the deadline API.
The optional receive budget counts payload bytes in one frame. Omitting it
allows any valid frame. Both operations can still claim their respective roles.

| Result | Meaning and caller action |
| --- | --- |
| `ok` | One complete frame was published or consumed. Advance any caller-owned send sequence only on success. |
| `would_block` | The lock was unavailable, or a send found the ring full. No frame moved. Service other work before retrying. |
| `empty` | The reader inspected the ring and found no frame and an open writer. |
| `budget_too_small` | The next valid frame exceeds the receive budget. It stays at the head. Retry with a larger budget. A zero-byte frame fits a zero-byte budget. |
| `closed` | The writer is closed. A reader sees this only after all queued frames have drained. |

Other errors keep their existing meanings. A malformed length fails validation
before the budget check. The deadline methods still report `timeout` on
unsuccessful zero-duration waits. Neither contention nor an empty ring proves
peer failure. A polling loop must bound its own work, including the number of
zero-byte frames it processes.

## Batch polling and queue statistics

`poll(max_frames, max_bytes)` tries the lock once and copies the longest
FIFO prefix within both limits. For example, given lengths 3, 0, 4,
`poll(3, 3)` returns the first two messages with `payload_bytes == 3`.
The next `poll(3, 3)` returns `budget_too_small` and leaves the four-byte
message in place. A zero frame limit returns `invalid_argument`. Empty
messages count toward the frame limit even when the byte budget is zero.

A nonempty batch returns `ok`. Check for `closed` on a subsequent call
after draining. With no frames available, an open ring returns `empty`.
Lock contention returns `would_block`. The reader holds the lock until
all copies finish, so choose a modest batch size for latency-sensitive peers.
Allocation failure throws before the read index advances. A malformed length
encountered during the scan fails the session and returns no partial batch.

`try_stats()` tries the same lock once without claiming either role. Use
the fields only when `status == Status::ok`. Contention returns `would_block`.
Every successful snapshot scans the occupied slot lengths under the lock,
validating them without copying payloads. Take snapshots outside tight loops.

| Fields | Scope |
| --- | --- |
| `queued_frames`, `queued_bytes`, `writer_closed` | Current shared state. Bytes exclude the ring headers and unused slot space. A closed writer may still have queued frames. |
| `writer_peak_frames`, `writer_peak_bytes` | Maximum occupancy at publication on this writer handle. Read these on the sole handle used for all sends. |
| `writer_full_events` | Calls on this handle that encountered a full ring, counted once per call even if a deadline send eventually succeeded. Lock contention alone does not count. |

Writer history follows the handle when moved. It starts at zero on a fresh
handle and disappears at destruction. Keep one writing handle from the first
send through the final snapshot. Alternating handles within one PID gives
incomplete history. The first send allocates one local 64-bit byte counter
per slot (at most 32 KiB). Each subsequent publication updates the peaks
in constant time using the counter at the current queue head. The shared V1
layout stays unchanged.

## Duplex lifecycle

1. A supervisor picks two fresh names and calls `Session::create` once for
   each direction. Keep both handles alive until the peers have opened them.
   Signal readiness only after both creations succeed. If setup fails, stop
   startup and clean up only names you own after confirming detachment.
2. Peer A calls `Duplex::open(a_to_b, b_to_a)`. Peer B reverses the arguments.
   The names must differ after case normalization. Opening attaches both
   handles. Claim the writer on `outgoing()` and reader on `incoming()`
   explicitly for a readiness handshake, or let the first operations claim them.
3. Each peer services both directions. Avoid blocking both peers on a full
   outgoing queue. Use bounded polls or a dedicated reader, as in the
   [process test](../tests/test_peer.cpp).
4. Call `outgoing().close_writer()` and check the result. Continue receiving
   on `incoming()` through `closed`. The [RPC example](../examples/shm_ring_rpc.cpp)
   closes its request writer before waiting for the reply. Use an overall
   deadline and treat missing replies as unresolved if a peer fails.
5. Destroy the endpoints to release local handles. Destruction never signals
   EOF or removes a name. After all peers exit and cannot reopen, release
   the supervisor handles and call `Session::remove` for each name. Retire
   both names after an ambiguous failure.

## Synchronization and peer death

- POSIX: `shm_open`/`mmap` plus a POSIX named semaphore used as a binary lock. `sem_post` and successful `sem_trywait` operations provide the interprocess serialization/visibility boundary. Standard C++ mutexes and atomics are not assumed to be process-shared.
- Windows: `CreateFileMapping`/`MapViewOfFile` plus a named Win32 mutex. `WAIT_ABANDONED` poisons the session and returns `peer_failed`.
- Both backends serialize ring metadata and byte copies. The lock is held only for bounded in-memory work; operation deadlines use a local monotonic clock and cover lock contention and full/empty backpressure. POSIX `EINTR` retries are checked against that deadline.
- No backend recovers a frame interrupted by process death. POSIX named semaphores have no owner-death recovery: if a process exits while holding the semaphore, calls against that name time out. On Windows an abandoned mutex is reported and the session is marked failed. In either case, discard the old session and create a fresh unique name. Do not unlink/recreate a name while peers still use it.
- Death while idle is not automatically detected. A surviving writer may fill the ring and time out; a surviving reader may time out waiting for a producer. Callers decide whether a timeout is ordinary pressure or a failed peer, then abandon/recreate with a fresh unique name when appropriate.
- `Session::remove` is explicit and cannot observe remote mapping references. On POSIX, unlinking does not detach existing mappings and allows another process to create a new object with that logical name. Only call it after all peers have exited and cannot reopen the name. Session destructors never unlink.

## Deliberate limits

The [V1 ABI and lifecycle decision](v1-contract.md) records why these limits are intentional.

V1 is SPSC per direction only: no MPMC claims, process-shared pointers, durable replay, live resize, cross-host shared memory, crash repair, or lock-free path. These are outside the correctness milestone.
