# Shuttle IPC for Python

Python bindings for the Shuttle C++20 shared-memory transport. Each local
ring has one writer and one reader, with a bounded FIFO of binary messages.
The `shuttle-ipc` wheel contains the native extension. It has no Python runtime
dependencies. The standalone C++ project still builds without Python.

## Install a wheel

Use standard GIL-enabled CPython 3.12 or newer. Download and extract the
matching artifact from the repository's **Python wheels** GitHub Actions run.
Point pip at the directory containing the extracted wheel.

```sh
python -m pip install --no-index --find-links ./dist shuttle-ipc==0.1.1
```

The CI matrix builds one `cp312-abi3` wheel per target and tests that same
file on CPython 3.12, 3.13, 3.14 and 3.15. Targets are Windows x64,
Linux x86-64 with glibc 2.28 or newer, and macOS 11+ on Apple Silicon and
Intel. Free-threaded CPython and PyPy are outside this matrix. The Python
ABI tag describes interpreter compatibility. Use matching Shuttle sources,
native toolchains and architectures for peers sharing a V1 ring.

## Exchange bytes between processes

Run the writer first. Choose a fresh name each run and use it in both
terminals. Keep the writer's handle open until the reader exits.

```python
from shuttle_ipc import Session, Status

name = "orders_001"
with Session.create(name, capacity=4, max_payload_bytes=256) as writer:
    if writer.send(b"order\x00\xff", timeout_ms=500) != Status.OK:
        raise RuntimeError("send failed")
    if writer.close_writer() != Status.OK:
        raise RuntimeError("could not signal EOF")
    input("Run the reader, then press Enter after it exits.")
Session.remove(name)
```

Run this reader in the other terminal.

```python
from shuttle_ipc import Session, Status

with Session.open("orders_001") as reader:
    result = reader.receive(timeout_ms=500)
    if result.status == Status.OK:
        print(result.message)
    print(reader.receive().status)  # Status.CLOSED after drain
```

## API and lifetime

- Send immutable `bytes`. Convert mutable buffers with `bytes(buffer)` before
  calling. The extension keeps the input alive during the synchronous copy
  and releases the GIL during native waits. Received messages are independent
  Python `bytes`. A zero-byte message is `b""`. An unsuccessful receive has
  `message is None`.
- `send`, `receive`, `claim_writer`, `claim_reader` and `close_writer` default
  to 1,000 milliseconds. `try_send`, `try_receive(max_bytes)` and
  `poll(max_frames, max_bytes)` attempt the lock once. Handle `WOULD_BLOCK`,
  `EMPTY`, `BUDGET_TOO_SMALL`, and `CLOSED` explicitly. Advance a producer
  sequence only on `OK`. Poll results expose `status`, `messages` and
  `payload_bytes`. A frame that exceeds the remaining budget stays queued.
- `session.options` reports the configured limits. Check `try_stats().status`
  before using occupancy. Writer peaks and full-ring events belong to the
  writing handle. A timeout gives no proof of peer failure.
- `Duplex.open(outgoing_name, incoming_name)` attaches to two rings created
  by the supervisor. Reverse the names for the other peer. Close the
  `outgoing` writer and drain `incoming` independently. Use one thread per
  direction. Concurrent calls on the same handle, including `close()` during
  a wait, raise `RuntimeError`.
- `close()` and context exit release the local handle. Only `close_writer()`
  signals EOF. Have the owner call `Session.remove(name)` after all peers
  have exited and cannot reopen the name. Use fresh names after a crash.

## Build and verify from a checkout

With Python 3.12+, pip, a C++20 toolchain and CMake 3.26+, run these commands
from the repository root. Use an empty `dist/` directory for the build.

```sh
python scripts/build_wheel.py
python scripts/check_wheel.py
```

The first script builds a wheel and an independent C++ peer against a
temporary installation of the CMake package. The second installs the wheel
offline in a clean virtual environment, runs Python in isolated mode, and
checks all four Python/C++ process pairs. Pass additional interpreter paths
as positional arguments to test multiple versions. The Linux workflow uses
a manylinux container and auditwheel for portable artifacts. A plain local
Linux build targets the host.
