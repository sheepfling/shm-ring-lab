# Read the source without reading everything at once

Start with the [junior walkthrough](lab-path.md). On the first pass, trace
just one send and receive. Use this map to find the next layer only when you
have a question about it. The projects below illustrate related ideas, but
they do not all share a wire format.

## 1. Native C++: one ring

| Where to read | What to look for |
| --- | --- |
| [Public API](../include/shm_ring_lab/session.hpp), `Session` and `Status` | A session is one direction. Find capacity, maximum bytes per slot, owning received bytes, and the difference between closing the writer and releasing local handles. |
| [Shared layout](../src/protocol.hpp), `SharedHeader`, `SlotHeader`, `slot_offset` | Each slot reserves space for a payload and stores its actual length. The header stores the read/write indices and occupied count. It stores no process-local pointers. |
| [Core](../src/session.cpp), `Session::send` and `Session::receive` | Follow validation, role check, copy, and index/count update in that order. Find where the lock is released before retrying a full or empty ring. |
| [Core](../src/session.cpp), `create`, `open`, `close_writer`, and `remove` | Creation publishes an initialized layout. Open validates it; close signals drain; remove is a separate namespace operation. |
| [Platform boundary](../src/platform/backend.hpp) and the [POSIX](../src/platform/backend_posix.cpp) and [Windows](../src/platform/backend_windows.cpp) implementations | The same core gets its mapping and lock from different OS APIs. POSIX uses named shared memory and a semaphore. Windows uses a named mapping and mutex and can report an abandoned owner. Neither backend decodes messages. |

The [architecture diagram](architecture.md), [V1 protocol contract](protocol-v1.md)
and [compatibility decision](v1-contract.md) document this native implementation.
They are not a specification for the Java prototype.

## 2. Examples: one question per program

| Where to read | What it answers |
| --- | --- |
| [Native CLI](../examples/shm_ring_demo.cpp), `produce` and `consume` | How does a line from stdin become one frame? Why does consuming an empty but open ring retry while draining a closed ring ends the loop? |
| [Native CLI](../examples/shm_ring_demo.cpp), `duplex` | Why do opposite directions need separate rings? Find the two local work paths, the local console queue, and the distinction between normal input EOF and fatal shutdown. |
| [Minimal RPC](../examples/shm_ring_rpc.cpp), `serve_one` and `call_one` | What happens when the client closes only its request writer, then reads the reply? Where does the application define what `add` means? |
| [Typed example](../examples/shm_ring_typed.cpp) and [codec](../examples/typed_messages/protocol.hpp) | Where are the tag and correlation ID written? How does a valid ring frame still get rejected as an invalid application message? |
| [Typed endpoint](../examples/typed_messages/ring_endpoint.hpp) | Where does a receive result stop being opaque bytes? Transport statuses and protocol errors are separate outcomes. |
| [Optional ordered channel](../examples/typed_messages/ordered_channel.hpp) | Find the split in `OrderedSender::pump`, the size/index checks in `ingest`, and the ordered decode in `promote`. Then compare `try_pop` and `dispatch_one`: one queue, two ways to consume it. |

## 3. Evidence: start with the test matching your question

- [Native integration](../tests/integration.cpp) launches bounded child
  processes. The `TestCase` list in `main` names the nine native scenarios,
  including full/empty waits, wraparound, peer death, and bidirectional close.
- [Test peer](../tests/test_peer.cpp) is a fixture process, not a public CLI
  API. It can hold a lock or exercise invalid protocol states for tests. It is
  not a recommended pattern for application clients.
- [Codec tests](../tests/typed_protocol.cpp) compare exact bytes and reject
  truncated or invalid application frames before dispatch.
- In [native integration](../tests/integration.cpp), `test_ordered_channel`
  injects controlled skew, duplicates and missing pieces. `test_ordered_duplex`
  fills both directions in separate processes and compares the full payload.
  These are bounded correctness tests, not performance benchmarks.

## 4. Other implementations, not drop-in peers

- In the [Python teaching guide](python-teaching-guide.md), start with the
  [threaded model](../examples/python/threaded_spsc.py) to see the indices
  and lock. Then compare its [process-shared version](../examples/python/process_spsc.py)
  to see what moves into shared state. The Python examples have their own
  synchronization and layout.
- The [Java guide](../java/README.md) compares positional file I/O
  ([FileRing](../java/src/main/java/lab/shmring/FileRing.java)) to a memory-mapped
  file ([MappedFileRing](../java/src/main/java/lab/shmring/MappedFileRing.java)).
  [Main](../java/src/main/java/lab/shmring/Main.java) and
  [MappedMain](../java/src/main/java/lab/shmring/MappedMain.java) exercise those
  separately. A mapped file can be shared between JVMs, but it is not the C++
  ring layout or Java's equivalent of a C++ memory-model guarantee.
- The benchmark helpers are [separate from correctness](../benchmarks).
  Use them only after the walkthrough, and report the environment and
  what was actually measured.
