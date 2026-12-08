# Start here: one-way rings, duplex, and RPC

[Try the one-message lab first](lab-path.md), then choose only the extensions you need.

**One SPSC ring goes one way.** SPSC means *single producer, single consumer*:
one writer and one reader **per ring**. Duplex means two rings pointing in
opposite directions. RPC is a request/reply convention you build on those two
rings; the ring library doesn't know what a method or reply is.

| What you want | Rings | Who sends? |
| --- | ---: | --- |
| Send logs from one process to another (simplex) | 1 | The logger writes; the collector reads. |
| Let two processes talk both ways (duplex) | 2 | Each process writes to its outgoing ring and reads its incoming ring. |
| Ask another process to do something and return a result (RPC) | 2 | The client writes requests; the server writes replies. |

```text
Client -- writes --> [ requests ] -- reads --> Server
Client <-- reads --- [ replies  ] <-- writes - Server
```

Neither process writes to the other process's outgoing ring. A second client
cannot simply join the same request ring as a second writer.

## Run your first request and reply

Build the C++ example from the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

On Linux or macOS, in **terminal 1**:

```sh
./build/shm_ring_rpc serve tutorial-req tutorial-reply
```

Wait for `Ready`. In **terminal 2**:

```sh
./build/shm_ring_rpc call tutorial-req tutorial-reply 20 22
```

On Windows with a Visual Studio generator, use PowerShell:

```powershell
# Terminal 1:
.\build\Release\shm_ring_rpc.exe serve tutorial-req tutorial-reply
# Terminal 2, after Ready:
.\build\Release\shm_ring_rpc.exe call tutorial-req tutorial-reply 20 22
```

A successful call prints **`42`**, then both processes exit. The server creates
and holds both rings, so you do not need separate host terminals. It serves one
request and waits at most 60 seconds for it; a new call needs a new server.
The order of the two **names** is the same for both commands: requests first,
replies second. By contrast, the generic `shm_ring_demo duplex` CLI takes
*local outgoing, local incoming*, so two duplex endpoints reverse their arguments.

After **both** processes exit, release the tutorial names on POSIX so you can rerun:

```sh
./build/shm_ring_demo cleanup tutorial-req
./build/shm_ring_demo cleanup tutorial-reply
```

Windows drops the named objects when the final peer handles close. If a peer is
still running, do not clean up and recreate its name. Choose a fresh pair of
names if you are not sure who still holds the old ones.

## What just happened?

1. The client sent `add 20 22` as one message and closed **only its request writer**.
2. The server read the entire request, did the addition, and sent `OK 42`
   on the reply ring. An invalid request gets an `ERR` reply.
3. The server closed its reply writer. The client drained its reply and saw
   end-of-stream. Closing the request writer did not close the reply reader.
   Bytes queued before writer close are still delivered.

Read the small [C++ example](../examples/shm_ring_rpc.cpp) for the exact API.
With **one** outstanding request, no request ID is necessary. If you allow
several calls concurrently, design correlation IDs, reply routing and timeout
behavior at your application layer, without adding writers/readers to either
SPSC ring. A timeout does not tell you whether the server ran the method, so
do not retry side-effecting requests blindly.

## Read next

- [Source tour](source-tour.md): follow one frame through the core, then read the adapters and tests.

- [Typed messages above the ring](typed-messaging.md): discriminated unions, request IDs, wire validation and sizing.

- [One-way tutorial](../README.md#try-one-producer-and-one-consumer): send three lines and compare the result.
- [Architecture](architecture.md) and [protocol contract](protocol-v1.md): layout, ownership, timeouts and cleanup.
- [V1 ABI and lifecycle decision](v1-contract.md): why this is same-build IPC, not a portable file or recovery protocol.
- [Python teaching examples](python-teaching-guide.md): learn the mechanics without C++.
- [Java mapped-file prototype](../java/README.md): separate implementation, not wire-compatible with the C++ example.
