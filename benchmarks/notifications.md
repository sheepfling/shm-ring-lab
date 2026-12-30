# How should a Shuttle peer wait?

[Full measurements](results/2026-12-29/notifications/measurements.md) · [Host details and raw trials](results/2026-12-29/notifications) · [Benchmark jobs](https://github.com/sheepfling/shm-ring-lab/actions/runs/52600837969)

**Keep native notifications as the default.** For a control lane that
often sits idle, start with zero spin and test tail latency on the target
machine. At zero spin, the pipe median round trip after a pause
was within 12% of the native median on all three hosted runners. Both were
much faster than 1 ms polling. On the hosted runners, a 50 µs spin helped
continuous request/reply medians, but could make occasional requests
substantially slower at p99.

All six policies send the same payloads through shared memory. **Pipe**
means a one-byte notification for a registered waiter. The [original pipe
benchmark](README.md) transferred the entire payload over a pipe.

Column suffixes are spin budgets in microseconds. Zero skips spinning.
When the queue is empty or full after spinning, **Native** waits for an OS
notification, **Pipe** waits for a pipe signal and **Poll** sleeps for a
requested 1 ms before trying again. A peer that finds data or space during
the spin never reaches its configured backend.

## Round-trip latency

Medians in microseconds over five trials. Lower is better. Each continuous
trial sent 1,000 64-byte requests, one at a time. In the paced trial the
requester slept for a requested 2 ms before each of 128 requests. The
pause is outside the round-trip measurement and gives the responder time
to enter its wait. Both tests include the echo and payload verification.

| Host | Measure | Native 0 | Native 50 | Pipe 0 | Pipe 50 | Poll 0 | Poll 50 |
|---|---|---:|---:|---:|---:|---:|---:|
| Linux | Continuous p50 | 29.25 | 14.94 | 32.60 | 13.96 | 1,072.18 | 13.86 |
| Linux | Continuous p99 | 52.46 | 31.36 | 61.37 | 28.41 | 2,133.72 | 27.70 |
| Linux | Paced p50 | 56.77 | 34.35 | 50.52 | 39.42 | 1,075.75 | 1,129.74 |
| Linux | Paced p99 | 91.71 | 1,159.23 | 100.44 | 1,167.25 | 1,098.49 | 1,158.53 |
| Windows Server | Continuous p50 | 46.50 | 41.30 | 49.10 | 41.30 | 16,231.30 | 41.70 |
| Windows Server | Continuous p99 | 81.70 | 95.90 | 77.90 | 93.00 | 32,081.50 | 31,674.90 |
| Windows Server | Paced p50 | 80.90 | 90.40 | 80.60 | 75.00 | 15,063.00 | 27,792.60 |
| Windows Server | Paced p99 | 145.50 | 165.20 | 156.00 | 157.10 | 29,491.90 | 29,735.20 |
| macOS Intel | Continuous p50 | 146.66 | 21.73 | 141.73 | 21.85 | 2,549.39 | 24.89 |
| macOS Intel | Continuous p99 | 280.97 | 140.98 | 233.53 | 138.79 | 10,493.15 | 6,758.13 |
| macOS Intel | Paced p50 | 236.47 | 245.42 | 244.15 | 254.67 | 4,021.45 | 3,974.47 |
| macOS Intel | Paced p99 | 337.51 | 472.62 | 357.27 | 2,423.77 | 13,941.62 | 14,755.04 |
| Windows 11 (local) | Continuous p50 | 18.80 | 32.10 | 24.60 | 29.60 | 31,064.40 | 69.90 |
| Windows 11 (local) | Continuous p99 | 65.90 | 85.10 | 87.00 | 86.50 | 32,140.50 | 32,068.80 |
| Windows 11 (local) | Paced p50 | 89.30 | 85.30 | 97.80 | 98.00 | 28,764.50 | 28,792.20 |
| Windows 11 (local) | Paced p99 | 174.70 | 196.00 | 204.20 | 199.00 | 30,133.00 | 29,757.90 |

- With zero spin, continuous pipe p50 was 3.35 µs slower than native on
  Linux and 2.60 µs slower on Windows Server. It was 4.93 µs faster on
  Intel macOS. The five-trial ranges overlapped on the Mac.
- On Linux, spinning for 50 µs reduced paced pipe p50 from 50.5 to 39.4 µs
  but raised p99 from 100 to 1,167 µs. On the Mac,
  paced pipe p99 rose from 357 to 2,424 µs. A paced trial contains only
  128 samples, so p99 is the second slowest request.
- On Windows Server, continuous polling with 50 µs spin measured 41.7 µs
  at p50 and 31.7 ms at p99. Looking at the median alone hides costly
  retries once the spin expires.
- Local Windows 11 favored zero spin even for continuous traffic. Native
  p50 went from 18.8 to 32.1 µs when spinning, and pipe p50 went from
  24.6 to 29.6 µs. Polling with spin was especially variable. Trial
  medians ranged from 24.5 µs to 31.0 ms. Measure on the deployment host
  before choosing a spin budget.

## Wait attempts and idle CPU

Each wait column sums attempts across both processes per trial. A wait
attempt can return immediately. It does not prove the kernel put the
thread to sleep, and it does not count bytes or signals. The idle trial
leaves the reader waiting for 500 ms before sending one frame.

| Host | Measure | Native 0 | Native 50 | Pipe 0 | Pipe 50 | Poll 0 | Poll 50 |
|---|---|---:|---:|---:|---:|---:|---:|
| Linux | Continuous waits | 1,998 | 0 | 1,999 | 0 | 2,031 | 0 |
| Linux | Paced waits | 256 | 135 | 256 | 140 | 505 | 498 |
| Linux | Idle waits | 1 | 1 | 1 | 1 | 471 | 472 |
| Linux | Idle CPU % | 0.04 | 0.05 | 0.04 | 0.05 | 0.79 | 0.77 |
| Windows Server | Continuous waits | 1,995 | 4 | 1,998 | 1 | 3,418 | 316 |
| Windows Server | Paced waits | 255 | 133 | 255 | 131 | 444 | 488 |
| Windows Server | Idle waits | 1 | 1 | 1 | 1 | 49 | 50 |
| Windows Server | Idle CPU % | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |
| macOS Intel | Continuous waits | 1,996 | 31 | 1,998 | 27 | 2,747 | 800 |
| macOS Intel | Paced waits | 256 | 247 | 256 | 252 | 602 | 593 |
| macOS Intel | Idle waits | 1 | 1 | 1 | 1 | 194 | 236 |
| macOS Intel | Idle CPU % | 0.05 | 0.06 | 0.06 | 0.06 | 2.11 | 2.86 |
| Windows 11 (local) | Continuous waits | 1,998 | 4 | 1,999 | 3 | 3,967 | 1,935 |
| Windows 11 (local) | Paced waits | 255 | 138 | 256 | 148 | 505 | 505 |
| Windows 11 (local) | Idle waits | 1 | 1 | 1 | 1 | 32 | 33 |
| Windows 11 (local) | Idle CPU % | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |

At 50 µs spin, all five Linux continuous pipe trials recorded zero
post-spin waits. Those trials measure the spin path. The corresponding
zero-spin trials recorded 1,998–1,999 waits each. In the 500 ms idle case
both notification backends used a single wait on every hosted platform.
Polling repeatedly woke to check the ring, even though there was no traffic.

CPU time is the sum across both workers as a percentage of one core.
A Windows zero may be below the timer resolution. Treat short Windows
readings as coarse. The full tables flag cases shorter than 150 ms.

## Payload throughput

Median MiB/s, higher is better. Duplex totals both directions. Application
semaphores bound the number of frames in flight, so a credit stall can
occur before the ring fills. Inspect the wait counts alongside throughput
in the full tables. The 1 MiB runs have only 32 timed frames per trial.

| Host | Measure | Native 0 | Native 50 | Pipe 0 | Pipe 50 | Poll 0 | Poll 50 |
|---|---|---:|---:|---:|---:|---:|---:|
| Linux | 1 KiB | 247.1 | 240.3 | 244.5 | 247.7 | 238.5 | 237.9 |
| Linux | 64 KiB | 4,734.0 | 4,641.6 | 4,115.7 | 4,735.8 | 4,085.1 | 4,636.2 |
| Linux | 1 MiB | 987.6 | 963.7 | 969.7 | 960.3 | 966.6 | 977.5 |
| Linux | 1 KiB duplex | 88.6 | 83.5 | 89.3 | 94.2 | 81.8 | 94.0 |
| Windows Server | 1 KiB | 99.7 | 94.3 | 97.9 | 93.7 | 85.9 | 91.1 |
| Windows Server | 64 KiB | 2,033.0 | 1,996.1 | 1,888.7 | 1,861.2 | 1,234.6 | 1,834.8 |
| Windows Server | 1 MiB | 817.8 | 817.6 | 814.4 | 806.6 | 743.5 | 808.6 |
| Windows Server | 1 KiB duplex | 60.6 | 64.3 | 61.6 | 67.0 | 78.6 | 87.3 |
| macOS Intel | 1 KiB | 58.3 | 80.7 | 86.8 | 48.4 | 72.1 | 67.8 |
| macOS Intel | 64 KiB | 755.1 | 165.0 | 343.6 | 494.4 | 571.5 | 748.0 |
| macOS Intel | 1 MiB | 1,144.9 | 1,006.5 | 1,503.5 | 1,362.5 | 1,488.5 | 961.1 |
| macOS Intel | 1 KiB duplex | 46.9 | 34.4 | 43.2 | 47.6 | 41.4 | 25.4 |
| Windows 11 (local) | 1 KiB | 137.6 | 126.3 | 125.8 | 129.3 | 106.8 | 122.9 |
| Windows 11 (local) | 64 KiB | 3,477.2 | 2,867.6 | 3,259.9 | 3,308.3 | 1,440.8 | 3,125.6 |
| Windows 11 (local) | 1 MiB | 1,561.5 | 1,721.6 | 1,685.4 | 1,920.7 | 1,050.3 | 1,497.4 |
| Windows 11 (local) | 1 KiB duplex | 168.7 | 155.4 | 155.2 | 154.6 | 117.0 | 125.7 |

No backend consistently led across stream sizes and hosts. In particular,
the Linux 1 KiB stream had a median of zero or one post-spin wait in more
than 8,000 frames for each policy. Small differences in that workload tell
us little about notification costs. Results include contention for the
existing OS lock and copying inside the critical section.

## Reproduce

The [Actions workflow](../.github/workflows/benchmarks.yml) defaults to
the `notifications` suite. It builds one local native wheel per runner.
From the repo root in an isolated CPython 3.12 environment with the
[native prerequisites](../bindings/python/README.md), use a new output
directory for each run.

```sh
python -m pip install --no-cache-dir .
python -I benchmarks/compare.py --wait-matrix --out benchmark-results/notifications-run
python benchmarks/report.py benchmark-results/notifications-run
```

The matrix fixes all six settings. To test a single policy against the
original socket and payload-pipe transports, omit `--wait-matrix` and set
`BENCH_NOTIFICATION`, `BENCH_SPIN_US` and `BENCH_POLL_INTERVAL_US` in the
environment. See the [C++](../docs/protocol-v1.md#configuring-deadline-waits)
and [Python](../bindings/python/README.md#tune-waits-per-handle)
configuration examples. The library takes explicit options, independent
of the benchmark environment.

### Evidence and scope

The hosted measurements used source `2994c63` and merge ref `024045a`.
Each platform ran one installed `shuttle-ipc` 0.1.1 build. Windows 11 adds a
separate local run. All four machines were x86-64.

| Host | Logical CPUs | CPython | C++ compiler | CMake |
|---|---:|---|---|---|
| Linux, Azure kernel 7.0.0-1024 | 4 | 3.12.16 | GCC 15.2.0 | 4.5.1 |
| Windows Server 2025 | 4 | 3.12.10 | MSVC 19.52.37032 | 4.5.0 |
| macOS 15.8.3 Intel | 4 | 3.12.10 | Apple Clang 17.0.0 | 4.4.3 |
| Windows 11, local | 32 | 3.12.13 | MSVC 19.51.36248 | 4.3.4 |

Each host completed 330 trials and verified 1,596,270 measured frame
deliveries, plus warmups. Each trial spawned two fresh worker processes.
Seed 4104 shuffled the workloads and the six policies in each repetition.
The harness warms up with up to 64 messages. A pipe endpoint opens lazily
on the first actual wait or signal, which can fall inside a timed burst.
Reported percentiles are medians of five nearest-rank trial percentiles.
See the [shared methodology](README.md#what-the-numbers-measure) for
payloads, credit limits, memory, control and slow-reader cases.

The archives contain host.json and compressed trials.jsonl.gz, including
all individual echo times and per-worker wait counters. To verify a saved
run, install the updated binding and point the reporter at its directory.

```sh
python benchmarks/report.py benchmarks/results/2026-12-29/notifications/linux
```
