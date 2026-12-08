# Large semantic messages over several rings

The [ordered channel](../examples/typed_messages/ordered_channel.hpp)
is an example adapter. It leaves the shared-memory layout alone. It is driven
by the application or its existing event loop; it does not start a daemon
or hand off raw fragments to application callbacks.

```text
submit(typed message) -> codec -> fragments -> lanes 0, 1, ...
                                                   |
try_pop() / dispatch_one() <- typed FIFO <- decode <- reassemble and resequence
```

A codec declares a `Message` type (for example, `std::variant<Ping, Blob>`),
encodes it to bytes, and decodes a complete byte span to
`std::optional<Message>`. Only those complete values are visible to the
application. The ring-owning code opens the agreed lanes and polls
`sender.pump()` and `receiver.pump()`; the business logic submits messages
and either drains the typed queue or asks the adapter to invoke one callback.
A callback runs synchronously on the calling thread, after removal from the
queue. Do not assume it runs on another worker or retries on exception.

## First useful profile

- One logical ordered stream per adapter direction. Each lane remains
  single-producer/single-consumer. All lanes use the same slot payload size,
  and the peers agree on limits and lane order before sending. Sessions must
  remain open until the application finishes pumping and draining them.
- A single submitted message is active at a time. `submit` does not imply
  delivery. A busy ring leaves the exact unsent fragment pending, and the
  owner drives retries via the nonblocking pump. It may call its own total
  deadline and discard the session; there is no indefinite blocking API.
- Each fragment carries a little-endian version/reserved prefix (4 bytes),
  logical sequence (8), total message bytes (4), and fragment index (4).
  The per-slot chunk is slot payload minus 20. Index modulo lane count
  selects the lane. Count and exact fragment length are derived from total
  size and agreed chunk size. This example uses no checksum, handshake or ACK.
- Receive polls rotate across lanes. A complete later message waits until the
  earlier one arrives. An identical fragment within an active assembly is
  ignored; conflicting fragments, malformed headers, or expired gaps fail
  the direction without skipping data. A valid frame ahead of the sequence
  window is parked while other lanes continue draining the missing head.
  A fragment for an already promoted sequence is stale, not a new delivery.
- Memory is bounded by the configured maximum encoded message size and
  sequence window: at most one active outgoing encoded message, at most
  one reassembly per sequence in the window, and no more than one window
  of decoded values queued for the app. Each lane can park at most one
  slot-sized frame ahead of the window. The trusted codec controls decoded
  object size. Defaults are 1 MiB per encoded message, eight sequences,
  and a one-second receive gap budget. A full semantic queue pauses polling
  and propagates backpressure instead of treating the consumer as a lost
  fragment. A completely silent stream is not a detectable gap; use an
  application deadline for that.
- Sequence is separate from request correlation. No global order across
  separate adapters. One sender/receiver owner each; calling these objects
  concurrently requires external scheduling. Start a fresh session after
  failure, not an implicit retry or a guessed resume point.

Configure with `-DBUILD_FRAGMENT_EXAMPLES=ON`, build, then run
`ctest --test-dir build -C Release -R shm_ring_ordered_channel -V`.
The bounded lab uses real rings and deliberately skewed arrival order: a
200-byte variant is split across 64-byte slots, a later complete message
arrives first, and the consumer observes only the two semantic values in
order. It additionally checks backpressure, duplicates and gap failure.

A second test, `shm_ring_ordered_duplex`, launches two processes and gives
each two capacity-two outgoing lanes. Both sides deliberately fill their
lanes before reading, then alternate a nonblocking send and receive step.
That avoids the deadlock you'd get by waiting for an entire send before
draining inbound frames. The test compares the full payload in both directions.

Use this adapter only when a logical message must span slots or lanes.
The simple typed endpoint does not need a fragment header. The fragment
transport and the variant codec are separate: `RawBytesCodec` returns the complete bytes
instead of dispatching a variant.
Both peers choose the framing mode up front. In the fragment-capable mode,
the sender decides how many fragments it needs from the encoded byte count,
not `sizeof(Message)`. With a 64-byte slot and 20-byte fragment header,
44 encoded bytes take one frame, 45 take two. Above the configured maximum
it rejects the message before writing any fragments.
