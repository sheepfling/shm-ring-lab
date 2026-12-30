# Shuttle roadmap

Shuttle is the CMake package for the C++20 transport in this repository.
The first release should let separately installed C++ and Python programs
exchange bounded binary messages on one machine. Each direction has one
writer and one reader. The lab stays runnable as a set of examples and tests.

**Current milestone — M6.1 and M6.2, release tooling and Python distribution.**
See the [measurements](benchmarks/README.md), the
[installation guide](README.md#use-the-c-library) or the
[standalone consumer](tests/consumer).
The first public release target is **v0.0.1a0** (Python version
`0.0.1a0`). Native notifications with a 50 µs spin remain the default.

## M1 · Package the C++ library

- [x] Keep the existing header, namespace, local target and [V1 session
  contract](docs/v1-contract.md). Export `Shuttle::shuttle` for installed and
  embedded CMake consumers.
- [x] Install the library, public header, [MIT license](LICENSE) and relocatable
  CMake package with version checks and transitive link requirements.
- [x] Allow a library-only build. Keep the default lab build and optional
  experiments working without requiring downstream projects to build them.
- [x] Add a separate CMake project that finds a moved installation, links
  using only the public target, and verifies binary data and drain after close.
- [x] Confirm both the [CI package test](.github/workflows/cmake.yml) and
  original process tests on Windows, Linux and macOS for the release candidate.
  Record the source revision, platform, toolchain and results.

During 0.x, CMake accepts a requested major and minor with an equal or newer
patch in that series. Use `EXACT` to pin a package version. The V1 mapping
still requires peers from the same compatible build on the same host.

### Local checks on 2026-12-29

Working tree based on `c6fb9ac`, Release builds with typed and fragment
tests enabled. The standalone consumer opens two handles in one process.
The lab correctness suite covers separate processes.

| Environment | Lab tests | Consumer after relocation |
| --- | --- | --- |
| Windows x64, MSVC 19.51.36248, CMake 4.3.4 | 6/6 passed | 1/1 passed |
| Ubuntu x86-64 on WSL2, GCC 15.2, CMake 4.2.3 | 6/6 passed | 1/1 passed |

### Hosted checks on 2026-12-29

[PR #8](https://github.com/sheepfling/shm-ring-lab/pull/8) at `4bfc868`
passed [GitHub Actions](https://github.com/sheepfling/shm-ring-lab/actions/runs/52572903049)
on merge ref `29501c9`. Ubuntu (GCC 15.2), macOS 15 Intel (Apple Clang 17)
and Windows (MSVC 19.52) each passed both default tests, the relocated
consumer and all four optional adapter tests.

## M2 · Make flow control and lifecycle explicit

- [x] Add [single-attempt send and receive](docs/protocol-v1.md#single-attempt-operations)
  with a per-frame receive budget. Preserve the deadline API and V1 layout.
- [x] Test lock contention, full-ring retry, control progress on an independent
  ring, zero-byte frames and draining after a short read.
- [x] Add [bounded batch polling](docs/protocol-v1.md#batch-polling-and-queue-statistics)
  by frame and byte count.
- [x] Expose live queue depth and payload bytes, with peak occupancy and
  full-ring backpressure counters on the writing handle.
- [x] Add a duplex helper over two independent sessions and document the
  [ownership and shutdown sequence](docs/protocol-v1.md#duplex-lifecycle).

**Acceptance.** Fill a ring, reject the next write without consuming a
sequence number in the caller, drain and retry in order. A small read budget
must preserve the pending frame. Demonstrate control progress while a separate
data ring is full. Distinguish graceful drain, timeout and terminal failure.

## M3 · Bind Python to the native implementation

The optional [shuttle-ipc package](bindings/python/README.md) wraps the
native C++ implementation. Waits release the GIL. The Python and Java
teaching examples remain independent.

- [x] Expose sessions, duplex endpoints, flow control, polling and statistics.
- [x] Build stable-ABI wheels and test clean installs with a separately
  installed C++ peer in the [wheel workflow](.github/workflows/wheels.yml).
- [x] Require the same process suite on CPython 3.12 through 3.15 before
  uploading each Windows, Linux, macOS Intel and macOS Apple Silicon artifact.

**Acceptance.** From clean installs, test Python to Python, C++ to C++ and
both mixed directions across real process boundaries. Include empty and
binary messages, maximum payload, wraparound, pressure, close and cleanup.
Record the matching native build used by each pair.

## M4 · Measure against local sockets and pipes

- [x] Compare the installed Python binding with sockets and pipes in two
  processes. Match payloads, frame counts and application queue limits.
- [x] Exercise ping-pong, one-way bursts, simultaneous duplex traffic, slow
  readers, control echoes beside a full data lane and idle peers. Cover empty
  messages through the 1 MiB cap.
- [x] Retain [raw trials and measurements](benchmarks/README.md) for Linux,
  Windows and Intel macOS. Keep the [workflow](.github/workflows/benchmarks.yml)
  repeatable without a performance threshold.
- [x] Replace fixed queue polling with [configurable waits](docs/protocol-v1.md#configuring-deadline-waits).
  Compare the original and updated wheels on the [same hosts](benchmarks/waits.md),
  including idle and active CPU costs.
- [x] Add opt-in pipe notifications for empty and full queues. Measure
  [six wait configurations](benchmarks/notifications.md) with each backend
  at zero and 50 µs of spin, including requests after an idle period.

**Acceptance.** Verify delivered counts and contents before reporting rates.
Retain warmup settings, raw results from at least five measured trials,
median throughput, round-trip p50/p95/p99, CPU, peak resident memory and
backpressure counts with platform and build details. Use the results to decide
whether to change the current copying, synchronization or polling strategy.

## M5 · First downstream integration — Ophiuchus

**First local trial passed.** Ophiuchus branch `codex/shuttle-m5` at
`ba3faa0` contains the optional adapter and `docs/Shuttle-Campus-Trial.md`.
Shuttle provides the installed wheel, including type declarations for the
native extension. Native notifications with a 50 µs spin remain the default.

From that Ophiuchus checkout with the wheel installed, run

```sh
python -IB -m unittest discover -s tools/distributed_organs -p "test_campus_shuttle.py" -v
```

Windows 11 x64 and Linux x86-64 under WSL matched all eleven outcome
fields from the unmodified POSIX socket exchange at Ophiuchus `c39ce66`.
Only the transport label differed. Both runs used the native implementation
at Shuttle `6c7a062`. Windows used the new typed wheel on CPython 3.12.
Linux used the M4 CI wheel on CPython 3.14. Tests covered foreign session
tokens, trailing bytes, control progress with a full data ring, bounded
send timeout and unresolved work after abrupt peer exit.

**M5 verified on all three x64 platforms.** On 2026-12-29, downstream
commit `ad677ea` built and installed Shuttle `4fc1e6c` on hosted Windows,
Linux and Intel macOS with CPython 3.12. Each passed the control and data
lane tests, failure cases and comparison against the same saved socket
reference. POSIX also ran the live socket comparison. Downstream Actions
runs 52606862011 and 52606986179 retain the per-platform results.
[Shuttle C++ tests](https://github.com/sheepfling/shm-ring-lab/actions/runs/52606727214)
and [x64 wheel checks](https://github.com/sheepfling/shm-ring-lab/actions/runs/52606727117)
passed separately. This covers one trusted workload. The release wheels
will be checked again under M6.6.

### Trial requirements

Exercise the existing two-process Campus experiment through an optional
Chorda adapter maintained downstream. Shuttle builds, tests and installs
without Ophiuchus. Keep Chorda framing, session binding, sequencing, model
callbacks and simulation time in the consumer. Keep native single-process
execution independent of IPC.

1. Preserve the local replay and socket implementation as references. Use
   the existing 16 KiB application payload limit plus the 36-byte CHD1 header
   per slot. Start with one complete frame per slot.
2. Provision four fresh rings for the two duplex lanes, control and data.
   Validate both handshakes and enforce independent progress and finite
   deadlines. Use a launcher that works on Windows as well as POSIX.
3. Deliver the control promise before either effect. Receipt alone grants
   no simulation progress. The first admission still blocks. After both
   effects are admitted, work before tick 17 becomes permissible.
4. Compare admission order, recipients, revocation, settlement and drain
   against the reference. Exercise wrong-session traffic, a stalled reader
   and abrupt peer exit. Report unresolved work explicitly.

**Acceptance.** Reproduce the reference outcomes with the installed bindings
on Windows and POSIX. Track the broader transport and simulation qualification
cases in the downstream Chorda IPC plan. This experiment covers one workload.

## M6 · Harden and release

### M6.1 · Release tooling

See the [release guide](docs/releasing.md) for the commands and artifacts.

- [x] Use a single version source for Python and the numeric CMake version.
- [x] Package maintainer commands under `python -m tools.release`. Share
  utilities for environment checks, builds, tests, validation and checksums.
- [x] Exercise a clean release rehearsal in CI without tagging or publishing.
  The [first alpha rehearsal](https://github.com/sheepfling/shm-ring-lab/actions/runs/52608119939/job/162793602999)
  at `460b92e` assembled `shuttle-release-candidate`. All four file hashes
  matched after download. See the [manifest](docs/rehearsals/460b92e.sha256).

### M6.2 · Python distribution

- [x] Build a source distribution and platform wheels, verify metadata,
  typing, license and checksums, and test installs outside the checkout.
  CPython 3.12–3.15 passed on Windows x64, Linux x86-64 and Intel macOS.
- [x] Configure separate GitHub approval environments restricted to `main`.
  Automate hash-checked staging, isolated installs and the
  [manual publication workflow](.github/workflows/publish.yml). The
  [offline rehearsal](https://github.com/sheepfling/shm-ring-lab/actions/runs/52618337130)
  passed on all three x64 hosts with both upload jobs skipped.
- [ ] Register the pending [TestPyPI publisher](docs/releasing.md#configure-trusted-publishing),
  upload the alpha with approval and verify all three index installs.
- [ ] After downstream qualification and release approval, activate the
  separate PyPI publisher and promote the identical files. Verify installs.

### M6.3 · C++ distribution

- [ ] Package relocatable headers, libraries, license and CMake configuration
  for each supported toolchain. Test consumers against extracted archives.

### M6.4 · Reliability

Run seeded long-duration load, startup races, malformed frames, allocation
limits, repeated restart and peer termination during publication and drain.
Test the Windows abandoned mutex and POSIX lost semaphore cases separately.
Use fresh names after failure and quarantine resources until detachment is
known. Keep every failure test under an external deadline.

**Acceptance.** Publish a tested OS, architecture and language matrix with
known limitations, reproducible commands, retained failure evidence, package
checksums and release notes. Re-run clean install and consumer tests against
the exact candidate artifacts before tagging a release.

### M6.5 · Developer experience

- [ ] Publish quickstarts, compatibility and upgrade guidance, troubleshooting
  and an installed diagnostic command that exercises two processes.

### M6.6 · Downstream qualification

- [ ] Repeat Campus against the exact release wheels on Windows, Linux and
  Intel macOS, with hashes and retained results. Track Apple Silicon separately.
  Windows 11 and Linux under WSL passed all four Campus tests using the
  exact rehearsal wheels from `460b92e`. Repeat on the final artifacts,
  including Intel macOS, before publishing.
- [ ] Verify mixed-build rejection and document the shared-memory compatibility
  policy before recommending independent peer upgrades.
