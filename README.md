# Shuttle IPC

A small C++20 project for sending bounded messages between two independent processes. Build it, start a consumer, then feed lines to a producer. Each message is copied through a FIFO shared-memory ring.

**Using this in another project?** [Install the Shuttle CMake package](#use-the-c-library).
For Python, see the [native wheel and two-process example](bindings/python/README.md).
The [roadmap](ROADMAP.md) covers benchmarks and the first downstream integration.
See the [alpha release guide](docs/releasing.md) for packaging and checks.
Licensed under [MIT](LICENSE).

The C++ send API takes a non-owning `std::span<const std::byte>`; use `std::as_bytes(std::span{buffer})` for contiguous storage. The caller's bytes only need to remain valid until `send` returns. This does not change the shared-memory frame format.

**New here? [Start with the quickstart](docs/start-here.md).** One SPSC ring is
one-way. Duplex uses two rings, one per direction. The quickstart builds and
runs a two-process request/reply example. For the smallest working setup
and the opt-in adapters, follow the [junior walkthrough](docs/lab-path.md). The [source tour](docs/source-tour.md) maps each experiment back to the code.

Each ring has one writer process and one reader process (SPSC). The library
uses operating-system synchronization and copies whole messages.

## Use the C++ library

With CMake 3.20+ and a C++20 compiler, build and install just the library
from the repository root. These commands work in PowerShell and POSIX shells.

```sh
cmake -S . -B build-library -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DSHUTTLE_BUILD_EXAMPLES=OFF
cmake --build build-library --config Release
cmake --install build-library --config Release --prefix build-prefix
```

In a separate CMake project, link the public target after defining your executable.

```cmake
find_package(Shuttle 0.0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE Shuttle::shuttle)
```

Include `<shm_ring_lab/session.hpp>` and use `shm_ring_lab::Session`.
Use `send` and `receive` with a timeout, or use
[`try_send` and `try_receive`](docs/protocol-v1.md#single-attempt-operations)
for a single attempt with an optional receive byte limit.
For bursts, [`poll` and `try_stats`](docs/protocol-v1.md#batch-polling-and-queue-statistics)
bound work and report occupancy. [`Duplex::open`](docs/protocol-v1.md#duplex-lifecycle)
pairs two existing rings for request and reply.
The target supplies the C++20 requirement, include path and platform libraries.
Point `CMAKE_PREFIX_PATH` at the absolute installation prefix. For example,
run the [standalone consumer](tests/consumer/main.cpp) from this repository root.

```sh
cmake -S tests/consumer -B build-consumer -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/build-prefix"
cmake --build build-consumer --config Release
ctest --test-dir build-consumer -C Release --output-on-failure
```

For a source dependency, replace `find_package` with
`add_subdirectory(path/to/shm-ring-lab)` and link the same target. Embedded
builds skip the lab executables, tests and install rules. The existing
`shm_ring_lab` build target and namespace remain available.

The default package is a static library. Build both peers from the same
revision with compatible architecture and compiler settings. Package version
checks cover CMake selection. See the [V1 contract](docs/v1-contract.md) for
the native shared-memory layout and cleanup rules.

## Build and test

### Linux and macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux proof in Docker

With Docker Engine or Docker Desktop already running:

```sh
bash scripts/docker-linux-proof.sh
```

The script builds a Debian Bookworm image, builds the project inside it, runs the default CTest suite three times, then starts a host, producer, and consumer as separate processes. The process proof sends 5,000 ordered frames, checks the received count and full byte stream, and prints the SHA-256 digest. The container reports its actual OS, architecture, compiler, and CMake versions. It does not change Docker daemon networking or security settings.

### Windows (Visual Studio 2022 / MSVC)

The CMake preset requires CMake 3.21 or newer:

```bat
cmake --preset windows-msvc-x64
cmake --build --preset windows-msvc-x64-release --parallel
ctest --preset windows-msvc-x64-release
```

The full native PB-MSI checklist is in [`docs/windows-proof-checklist.md`](docs/windows-proof-checklist.md).

## Try one producer and one consumer

The `host` command creates a session and keeps its handles open until you press Enter. That matters on Windows, where named mappings and mutexes disappear when the last process closes its handles. On POSIX, it also gives the example one simple lifetime to follow.

### Linux and macOS

From the project directory, prepare three lines:

```sh
mkdir -p showcase-data
printf 'oak\npine\nmaple\n' > showcase-data/input.txt
```

Open three terminals in the project directory.

**Terminal A — create and hold the session:**

```sh
build/shm_ring_demo host showcase 4 256
```

**Terminal B — start the consumer:**

```sh
build/shm_ring_demo consume showcase > showcase-data/received.txt
```

**Terminal C — send the three lines:**

```sh
build/shm_ring_demo produce showcase < showcase-data/input.txt
```

After the producer and consumer exit, check the message count and exact contents:

```sh
set -e
test "$(wc -l < showcase-data/received.txt | tr -d '[:space:]')" = 3
cmp showcase-data/input.txt showcase-data/received.txt
echo "PASS: 3 messages match byte-for-byte"
```

Then press Enter in Terminal A. Once all peers have exited, remove the session:

```sh
build/shm_ring_demo cleanup showcase
```

### Windows (Command Prompt)

Prepare the same input in the project directory:

```bat
if not exist showcase-data mkdir showcase-data
(echo oak& echo pine& echo maple) > showcase-data\input.txt
```

Open three Command Prompt windows in the project directory.

**Terminal A — create and hold the session:**

```bat
build\windows-msvc-x64\Release\shm_ring_demo.exe host showcase 4 256
```

**Terminal B — start the consumer:**

```bat
build\windows-msvc-x64\Release\shm_ring_demo.exe consume showcase > showcase-data\received.txt
```

**Terminal C — send the three lines:**

```bat
type showcase-data\input.txt | build\windows-msvc-x64\Release\shm_ring_demo.exe produce showcase
```

After both peers exit, compare the files and verify the count:

```bat
fc /b showcase-data\input.txt showcase-data\received.txt && powershell -NoProfile -Command "$inputPath='showcase-data\input.txt'; $outputPath='showcase-data\received.txt'; $count=@(Get-Content -LiteralPath $outputPath).Count; $inputHash=(Get-FileHash -Algorithm SHA256 -LiteralPath $inputPath).Hash; $outputHash=(Get-FileHash -Algorithm SHA256 -LiteralPath $outputPath).Hash; if($count -ne 3 -or $inputHash -ne $outputHash){ Write-Error 'count or SHA256 mismatch'; exit 1 }; Write-Output ('PASS messages=' + $count + ' SHA256=' + $inputHash)"
```

Press Enter in Terminal A after the peers have exited, then run:

```bat
build\windows-msvc-x64\Release\shm_ring_demo.exe cleanup showcase
```

## Platform status

| Platform | Backend in the project | Verification status |
| --- | --- | --- |
| macOS | POSIX shared memory and named semaphore | On 2026-11-02, the native Apple Silicon build passed all 9 process-level correctness scenarios with Apple Clang 21.0.0 and CMake 4.4.4. The GitHub Actions macOS runner also passed. The earlier 2026-10-11 three-run result covered 8 scenarios. |
| Linux | POSIX shared memory and named semaphore | On 2026-11-02, GitHub Actions Ubuntu passed the native-host build and all 9 CTest scenarios. The separate Docker proof passed in Debian 12 (Bookworm) on LinuxKit 7.0.12 / aarch64, with GCC 12.2.0 and CMake 3.25.1: all 9 current CTest scenarios passed 3 times, then 5,000 separate-process messages passed count, byte, and SHA-256 checks. |
| Windows | Win32 file mapping and named mutex | On 2026-11-02, the hosted Windows Server 2025 runner passed CMake build and all 9 CTest scenarios using Visual Studio 2026 / MSVC 19.51.36260.0. The [native Windows run](docs/windows-native-evidence.md) later passed the same-session process and cleanup checks. Different-user/session validation remains open. |

The GitHub Actions Ubuntu job is native Linux-host evidence; Docker provides a separate Linux/aarch64 container run. Hosted Windows CI verifies the build and process scenarios, while the native run confirms same-session behavior only. See [the verification backlog](docs/verification-backlog.md) for the remaining checks.

## How it works

```mermaid
flowchart LR
  P[Producer process] -->|copied FIFO messages| R[Bounded shared-memory ring]
  R --> C[Consumer process]
  C -. reverse direction uses a second ring .-> P
```

The application API is in [`include/shm_ring_lab/session.hpp`](include/shm_ring_lab/session.hpp); the operating-system boundary is in [`src/platform/`](src/platform/). No C++ mutex or atomic is assumed to work between processes. Shared data contains fixed-width fields and bytes, never process-local pointers or handles.

Messages are limited to 1 MiB each and rings to 4096 slots (the mapping is capped at 64 MiB). Writes and reads copy complete messages while holding the OS lock. Full and empty rings wait only until the caller's deadline. `close_writer()` lets the consumer drain queued messages before it observes end-of-stream.

Sessions are transient, not durable. A crashed process does not trigger frame recovery. POSIX named semaphores cannot recover a lock permit abandoned by a dead process; Windows reports an abandoned mutex and this implementation fails the session. Discard that session and use a fresh name. On POSIX, call `cleanup` only after every peer has exited and can no longer open the name; unlinking earlier can split peers across two objects. See the [V1 protocol notes](docs/protocol-v1.md) for the full contract.

## Python teaching examples

The [Python SPSC ring guide](docs/python-teaching-guide.md) walks from a
threaded four-slot ring to a process-shared fixed-layout byte ring. Both use
locks and conditions to teach publication, release, FIFO behavior, timeouts,
and shutdown; they do not replace or alter the production C++ transport. Run
them with the standard library:

```sh
python3 examples/python/threaded_spsc.py
python3 examples/python/threaded_spsc.py --test
python3 examples/python/process_spsc.py
python3 examples/python/process_spsc.py --test
```

## How fast is it?

See the [two-process measurements](benchmarks/README.md) for Python on Linux,
Windows and Intel macOS. Compare 64-byte round trips, streaming up to 1 MiB,
duplex traffic, backpressure and idle CPU against local sockets and pipes.
The [before and after comparison](benchmarks/waits.md) measures the default
50 microsecond spin followed by OS notifications. The [notification
comparison](benchmarks/notifications.md) tests native wakes, one-byte
pipe signals and timed polling with zero or 50 microseconds of spin.
Choose the backend and spin budget per
handle in [C++](docs/protocol-v1.md#configuring-deadline-waits) or
[Python](bindings/python/README.md#tune-waits-per-handle).
