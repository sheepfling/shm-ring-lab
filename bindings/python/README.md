# Shuttle IPC for Python

Python bindings for the Shuttle C++20 shared-memory transport. Each local
ring has one writer and one reader, with a bounded FIFO of binary messages.
The `shuttle-ipc` wheel contains the native extension. It has no Python runtime
dependencies. The standalone C++ project still builds without Python.

## Install a wheel

The first public alpha is planned as `v0.0.1a0` (Python `0.0.1a0`).
Use standard GIL-enabled CPython 3.12 or newer. Download and extract into `./dist/local` the
matching artifact from the repository's **Python wheels** GitHub Actions run.
Point pip at the directory containing the extracted wheel.

```sh
python -m pip install --no-index --find-links ./dist/local shuttle-ipc==0.0.1a0
```

The CI matrix builds one `cp312-abi3` wheel per target and tests that same
file on CPython 3.12, 3.13, 3.14 and 3.15. Targets are Windows x64,
Linux x86-64 with glibc 2.28 or newer, and macOS 11+ on Apple Silicon and
Intel. Free-threaded CPython and PyPy are outside this matrix. The Python
ABI tag describes interpreter compatibility. Use matching Shuttle sources,
native toolchains and architectures for peers sharing a V1 ring.

## Tune waits per handle

The default retries for up to 50 microseconds before parking on the OS.
Set `spin_us=0` for immediate parking on a mostly idle lane. Use a positive
`poll_interval_us` to opt into periodic retries after the spin. The caller's
millisecond timeout bounds both phases. The policy stays local to the handle.

```python
from shuttle_ipc import Duplex, Session, WaitOptions

idle = WaitOptions(notification="pipe", spin_us=0)
burst = WaitOptions(notification="native", spin_us=50)
with Session.open("orders_001", wait=idle) as reader:
    print(reader.wait_options.spin_us)

with Duplex.open("requests", "replies", outgoing_wait=burst, incoming_wait=idle) as endpoint:
    print(endpoint.incoming.wait_options.poll_interval_us)
```

The names must already exist. `Session.create` also accepts `wait=`.
`notification="pipe"` sends a one-byte wakeup for a parked peer. The message
still travels through shared memory. `notification="poll"` defaults to 1 ms
between retries. For example, `WaitOptions(notification="poll", spin_us=0)`
skips the spin. With `notification="auto"` (the default), a positive
`poll_interval_us` selects polling and zero selects native notifications.
Explicit native or pipe settings reject positive polling intervals.

The two ends can choose different policies. Inspect the resolved policy
with `reader.wait_options.notification`. After a successful `try_stats()`
call, `wait_calls` counts how often that handle entered a post-spin wait.
On macOS before 14.4 native waits have a timed fallback. Both peers need
matching builds. On Linux and macOS, peers using pipes must run as the
same user and share the same `/tmp` directory. Call `Session.remove` after all handles are closed to remove
the FIFO names along with the session.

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
from the repository root. Use an empty output directory for the build.

```sh
python -m pip install -r tools/requirements.txt
python -m tools.release build --output dist/local
python -m tools.release test --output dist/local
python -m tools.release verify --output dist/local
```

The build creates a source archive, a wheel built from it and a C++ peer
linked to a temporary CMake installation. The test installs the wheel
offline in a clean virtual environment, runs Python in isolated mode, and
checks nine Python/C++ and notification combinations. Pass additional interpreter paths
as positional arguments to test multiple versions. The Linux workflow uses
a manylinux container and auditwheel for portable artifacts. A plain local
Linux build targets the host.
