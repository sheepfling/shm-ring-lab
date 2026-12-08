# Start small: choose only the behavior you need

**Start with one ring, one writer, one reader, one frame per message.**
No codec, request IDs, fragment headers, or receiver service are needed.
Each extension below is optional. These are not steps every application
must take.

| If you need… | Add… | Keep out for now |
| --- | --- | --- |
| A one-way byte pipe with message boundaries | [One ring](../README.md#try-one-producer-and-one-consumer) | Everything below |
| A request and a reply | [Two directional rings](start-here.md#run-your-first-request-and-reply) | A variant codec or fragment layer |
| Several well-defined message kinds | [The typed variant codec](typed-messaging.md) | Fragmentation if the encoded message fits |
| One message too large for a slot | [Fragment framing and reassembly](ordered-channel.md) on **one** ring first | Extra lanes and cross-lane resequencing |
| A measured need for concurrent lanes | [Striped reassembly and a typed queue](ordered-channel.md) | Retransmission or durability unless independently required |

Fragmentation and typed decoding are separate choices. You can reassemble
raw bytes without a variant codec, or decode a discriminated variant without
fragmenting anything. With both enabled, decode **after** the whole message
is rebuilt. Both peers must use the same framing for a session.

## Exercise 1: see the plain ring

Build normally. In terminal 1, start the host and leave it running:

```sh
./build/shm_ring_demo host first-ring 2 16
```

In terminal 2, send and receive one line:

```sh
printf 'hello\n' | ./build/shm_ring_demo produce first-ring
./build/shm_ring_demo consume first-ring
```

With a Visual Studio generator, use `.\build\Release\shm_ring_demo.exe` in both PowerShell windows, and
replace `printf 'hello\n'` with `'hello'`. Keep the first terminal's host
alive until both peers have exited. The reader prints `hello`, drains the
writer's close, and exits. Stop the host and run the demo's
`cleanup first-ring` command before repeating on POSIX.

Now send two **different** lines the same way: they should come back in order.
Avoid sending more than two lines before starting the reader with this
two-slot ring; production would wait for a reader to free a slot. To see
the lab check full and empty behavior without orchestrating processes:

```sh
ctest --test-dir build -C Release -R '^shm_ring_correctness$' -V
```

A healthy ring publishes complete frames in FIFO order. Writer close drains
queued frames; it doesn't acknowledge that the reader's application processed
them. Multiple slots do not commit atomically, and separate rings do not share
an order. Process death is not durable delivery or safe replay.

## Exercise 2: predict what two slots do

Before running the correctness suite, sketch the metadata. The slot storage
wraps; there is no shifting of messages between slots.

| Step | Read index | Write index | Occupied |
| --- | ---: | ---: | ---: |
| Start | 0 | 0 | 0 |
| Send A | 0 | 1 | 1 |
| Send B | 0 | 0 | 2 |
| Receive A | 1 | 0 | 1 |
| Send C | 1 | 1 | 2 |
| Receive B, then C | 1 | 1 | 0 |

Notice that equal indices can mean *full* or *empty*. The count distinguishes
them in this implementation. Look for the copy and index updates in
`Session::send` and `Session::receive` in [the native core](../src/session.cpp).
A zero-duration attempt polls once; the demo's `consume` command instead
retries after each timeout. Do not confuse the CLI loop with a single API call.

## Exercise 3: follow the reply after half-close

Run the [two-terminal RPC example](start-here.md#run-your-first-request-and-reply).
Predict what will print if the client stops writing immediately after sending
`add 20 22`. It still prints `42`: the client closed its **request writer**,
not its reply reader. The server owns the writer on the reply ring. Try an
invalid operand (for example `nope 22`) on a fresh pair of rings: the server
returns an application error in a valid ring frame, and the client exits
nonzero after draining the reply. That is not ring corruption.

## What can I count on?

| Situation | What a cooperating caller can expect | What it cannot infer |
| --- | --- | --- |
| An accepted frame on a healthy ring | One whole copied message, FIFO for that direction. The returned bytes are local to the reader. | Application processing, a reply, or order across rings. |
| Full, empty, or lock contention | The operation can time out; data is not evicted from a full ring to make room. | That a peer died; this can be ordinary backpressure. A time budget is not a hard real-time scheduling guarantee. |
| Normal writer close | No more sends in that direction. Read remaining frames, then `closed`. | That the reverse direction closed or that the name was removed. |
| Size limit or extra producer/consumer | Oversized input returns `too_large`; competing processes claiming a role get `role_in_use`. | Automatic resizing, safe multi-writer use, or PID-based liveness. |
| Invalid layout or abandoned owner | Invalid layout is rejected. Windows reports an abandoned mutex as a session failure; after a POSIX semaphore-owner death, operations can time out. | Safe repair, replay, durability, or exactly-once application effects. Retire the old session and create a fresh one. |
| Multi-slot message interrupted | The optional adapter withholds partial messages; if a known gap expires it fails the channel. | Atomicity of several slots or automatic retransmission. Before any fragment appears, a silent peer is not a detectable sequence gap. |

These claims assume same-host, matching C++ layout and cooperating peers.
They are not claims about network filesystems, arbitrary binaries, or access
isolation between Windows users. See [the full protocol](protocol-v1.md).

## Exercise 4: turn opaque frames into semantic messages

Choose the smallest pipeline that meets your need:

```text
Small typed message:
  typed value -> encode -> one ring frame -> validate tag -> typed value

Large typed message:
  typed value -> encode -> fragments -> ring(s) -> whole bytes -> decode -> typed queue

Large raw message:
  bytes -> fragments -> ring(s) -> whole bytes
```

Follow [the typed Ping/Add walkthrough](typed-messaging.md): the test client
sends an unknown tag first. Predict which callbacks or handlers should run:
no handler for the bad tag, then two normal replies. Follow [the optional
fragment lab](ordered-channel.md) to see how a complete later sequence waits
for the head and how a full queue applies backpressure. The consumer can pop
values or dispatch callbacks; it does not inspect slot headers or incomplete
payloads. The endpoints must agree on the wire mode and use the same codec
contract; direct and fragment frames are not interchangeable.

## Enable an extension only when you reach it

The two CMake options default to **OFF** and are independent. The build
commands below use separate directories so the plain lab stays plain.

```sh
cmake -S . -B build-typed -DBUILD_TYPED_EXAMPLES=ON
cmake --build build-typed --config Release
ctest --test-dir build-typed -C Release -R '^shm_ring_typed_' --output-on-failure

cmake -S . -B build-fragments -DBUILD_FRAGMENT_EXAMPLES=ON
cmake --build build-fragments --config Release
ctest --test-dir build-fragments -C Release -R '^shm_ring_ordered_' --output-on-failure
```

The fragment suite checks both raw and typed reassembly; it doesn't require
building the separate typed CLI. CI also enables both options and runs the
extension tests, so opt-in does not mean untested.

When you want to read the code, use the [source tour](source-tour.md) instead of starting with the platform backends.
