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
