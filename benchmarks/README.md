# Shuttle, sockets and pipes from Python

**[Compare native, pipe and polling waits at zero and 50 µs spin](notifications.md).**
See also the [paired before and after measurements](waits.md).
A pipe notification carries a wakeup byte. The pipe transport below carries
the entire message.
The original M4 measurements below used fixed polling.

[Full measurements](results/2026-12-29/measurements.md) · [Raw trials and host details](results/2026-12-29) · [Actions run](https://github.com/sheepfling/shm-ring-lab/actions/runs/52587241741)

On 2026-12-29 we compared the installed `shuttle-ipc` 0.1.1 wheel with
Python's standard library in two processes. The results include Python and
application overhead. A direct C++ benchmark would answer a different
question. All four hosts completed 200 trials apiece, checking 1,059,060
measured deliveries per host plus warmups.

## 64-byte round trip

Median p50 in microseconds, lower is better. One request is in flight.

| Host | Shuttle | Shuttle spin | Socket | Pipe |
|---|---:|---:|---:|---:|
| Linux | 1,072.31 | 9.04 | 14.57 | 23.89 |
| Windows Server | 16,208.40 | 5.40 | 22.70 | 22.20 |
| macOS Intel | 2,455.18 | 28.59 | 71.67 | 83.74 |
| Local Windows 11 | 31,505.40 | 6.90 | 17.60 | 20.90 |

Default Shuttle took milliseconds on each host. Sockets and pipes took
tens of microseconds. Spinning gave Shuttle the lowest median and p99 on
each host, at the cost of about one core even with an idle receiver. Default
Shuttle used 0.74% of one core at idle on Linux and 2.90% on macOS. Both
Windows runs recorded zero at the available CPU timer resolution.

All four transports finished the separate control exchanges while the data
window stayed full. Default Shuttle control p50 still reached 1.07 ms on
Linux, 16.32 ms on Windows Server and 2.02 ms on macOS.

## Streaming and duplex

Median payload MiB/s, higher is better. Duplex sums both directions.

| Host | Workload | Shuttle | Shuttle spin | Socket | Pipe |
|---|---|---:|---:|---:|---:|
| Linux | 1 KiB | 33.2 | 211.8 | 433.9 | 305.5 |
| Linux | 64 KiB | 1,405.3 | 4,447.4 | 4,703.9 | 1,081.7 |
| Linux | 1 MiB | 993.1 | 1,025.2 | 1,508.6 | 810.4 |
| Linux | 1 KiB duplex | 53.5 | 56.0 | 452.0 | 134.6 |
| Windows Server | 1 KiB | 190.3 | 366.1 | 164.5 | 98.5 |
| Windows Server | 64 KiB | 3,416.0 | 6,200.6 | 3,510.4 | 2,035.8 |
| Windows Server | 1 MiB | 2,104.3 | 2,368.7 | 2,174.6 | 2,152.2 |
| Windows Server | 1 KiB duplex | 131.8 | 71.9 | 243.0 | 96.8 |
| macOS Intel | 1 KiB | 12.2 | 70.5 | 85.7 | 97.1 |
| macOS Intel | 64 KiB | 513.3 | 1,971.7 | 129.5 | 587.2 |
| macOS Intel | 1 MiB | 1,627.5 | 2,451.7 | 130.8 | 359.8 |
| macOS Intel | 1 KiB duplex | 24.7 | 58.2 | 86.9 | 67.8 |
| Local Windows 11 | 1 KiB | 109.9 | 280.8 | 146.4 | 97.6 |
| Local Windows 11 | 64 KiB | 1,507.7 | 5,596.8 | 3,091.8 | 1,558.0 |
| Local Windows 11 | 1 MiB | 1,383.8 | 2,251.4 | 2,407.7 | 2,144.7 |
| Local Windows 11 | 1 KiB duplex | 127.7 | 175.9 | 200.4 | 77.2 |

- **Linux** had the highest median throughput with sockets at every stream
  size. At 1 KiB, sockets moved about 13 times as much data as default
  Shuttle. Shuttle beat pipes at 64 KiB and 1 MiB.
- **Windows** was sensitive to the host. Default Shuttle beat sockets at
  1 KiB on the runner in four of five trials, but lost all five on the local
  machine. Busy polling led both Windows hosts at 1 KiB and 64 KiB.
- **Intel macOS** showed a clear use case for large frames. At 1 MiB,
  default Shuttle delivered 4.5 times the pipe rate and 12.4 times the socket
  rate by median. Even the slowest Shuttle trial exceeded the fastest pipe
  trial. At 1 KiB the pipe and socket ranges overlapped substantially.
- **Duplex** favored sockets by median on all four hosts. A fast one-way
  stream did not guarantee fast two-way traffic.

## Original recommendation

Prioritize the wait strategy for request/reply. The [original deadline
loop](https://github.com/sheepfling/shm-ring-lab/blob/a1d5f3e/src/session.cpp) requested up to 1 ms of sleep when it finds a full
or empty ring. Wakeup can take longer and an echo can wait on both sides.
Polling the same rings immediately changes latency dramatically while
keeping message copies and native locking in place. This comparison also
changes the API call pattern, so it cannot isolate the cost of sleep alone.

Prototype a bounded spin followed by a notification-based wait, preserving
timeouts and shutdown. Rerun the idle, slow-reader, control and ping cases
before changing the default. Keep copying and synchronization as they are
until a separate experiment measures their costs. Keep sockets as the
baseline for a downstream integration, especially for control messages.

## Builds

The hosted jobs built from PR head [7100550](https://github.com/sheepfling/shm-ring-lab/commit/710055029594b1258b4d4c1e50e614c3d70646bb)
on merge ref `693c3fd`. Local Windows used the installed M3 wheel from the
same binding and transport sources. All hosts are x86-64.

| Host | Logical CPUs | Python | Native compiler | CMake |
|---|---:|---|---|---|
| Linux, Azure kernel 7.0.0-1024 | 4 | 3.12.16 | GCC 15.2.0 | 4.5.1 |
| Windows Server 2025 | 4 | 3.12.10 | MSVC 19.52.37032 | 4.5.0 |
| macOS 15.8.3 Intel | 4 | 3.12.10 | Apple Clang 17.0.0 | 4.4.3 |
| Local Windows 11 | 32 | 3.12.13 | MSVC 19.51.36248 | 4.3.4 |

## Reproduce a run

Use an isolated CPython 3.12 environment with the [native build prerequisites](../bindings/python/README.md).
From the repo root, use a fresh output directory each time.

```sh
python -m pip install -v --no-cache-dir . --log build-wheel.log
python -I benchmarks/compare.py --out benchmark-results/run
python benchmarks/report.py benchmark-results/run
```

Use `--smoke` on the measurement command to check wiring. It runs one short
pass and the report rejects it. Full runs default to five trials. Increase
`--trials` for longer experiments. Keep the build log and source commit with
the output. Set `BENCH_SOURCE` to the commit hash to include it in host.json.
The [Actions workflow](../.github/workflows/benchmarks.yml) sets this automatically
and uploads each runner's log and data. Select `original-comparison` for
this transport comparison or `notifications` for all six wait policies.
No speed threshold gates the build.

Each run writes host.json, trials.jsonl and summary.json. The archived runs
retain host.json and losslessly compressed trials.jsonl.gz, including the raw
round trips in nanoseconds. To regenerate the [full tables](results/2026-12-29/measurements.md)
from those records, run the following with the wheel installed.

```sh
python benchmarks/report.py benchmarks/results/2026-12-29/linux benchmarks/results/2026-12-29/windows benchmarks/results/2026-12-29/macos benchmarks/results/2026-12-29/local-windows
```

## What the numbers measure

Each trial spawns two fresh processes, opens the endpoints, prepares the
frames and warms up with the first 64 messages or the entire workload if
shorter. Both workers synchronize before timing. The timed loop includes
Python calls, copies, flow control and checking every frame against the
expected bytes in order. Nonempty payloads start with a sequence number.
Empty messages are checked by count and length. A mismatch, peer failure or
timeout fails the run. Five repetitions independently shuffle the cases and
transport order with seed 4104.

| Workload | Payload | Measured work per trial | In-flight limit per direction |
|---|---|---|---|
| Ping | 64 B | 1,000 echoes | 1 |
| Stream | 0 B, 64 B, 1 KiB, 64 KiB, 1 MiB | 16,384 / 16,384 / 8,192 / 512 / 32 messages respectively | 64, except 8 at 1 MiB |
| Duplex | 1 KiB | 4,096 messages each way, concurrent reader and writer threads | 64 |
| Slow | 1 KiB | 256 messages with a requested 1 ms sleep before each read | 16 |
| Control | 64 B | 500 echoes with four messages held on a separate data path | 1 control, 4 data |
| Idle | 64 B | One receive during a 500 ms pause followed by a wakeup | 1 |

- **Shuttle** uses a pair of native SPSC rings and 10-second deadlines.
  **Shuttle-spin** retries single-attempt calls immediately until successful.
  The parent watchdog bounds the run. Both use the same copying format.
- **Socket** uses a fixed-width stream with `sendall` and exact reads via
  `socketpair`. Linux and macOS use Unix-domain sockets. Windows uses
  loopback TCP with `TCP_NODELAY`. No application length prefix is needed.
- **Pipe** uses two one-way `multiprocessing.Pipe` connections and
  `send_bytes` / `recv_bytes`. No payload pickling. Pipes and sockets carry a
  one-byte token for a zero-byte event. Shuttle uses an empty frame.
- **Pressure** uses a shared semaphore per direction for stream, duplex and
  slow runs. A stall means the sender had to wait for a credit released
  after validation. All transports pay for this check. Kernel buffers differ,
  so stalls exclude time blocked inside a send. Control holds the separate
  data window full until both peers finish timing. It tests progress with a
  stopped reader, without ongoing traffic on that lane.

Rates use verified payload bytes and delivered messages divided by wall time
from the first worker starting to the last stopping. Echoes and duplex count
both directions. Startup and warmup are excluded. Latencies include checking
the reply. Each percentile is the median of five per-trial nearest-rank
percentiles. All other columns are also medians over trials.

CPU sums the two processes' CPU time as a percentage of elapsed time, so two
busy cores read 200%. Windows CPU time advances in coarse increments and can
read zero or overshoot on short cases. Treat differences below a clock tick
as unresolved. Peak memory is the larger worker's lifetime peak resident set
(Windows peak working set), including Python, warmup and reference frames.
It excludes the parent and cannot isolate the transport's memory cost.

Hosted scheduling, sleep granularity and short bursts can move these numbers
substantially. Compare transports on the same host. Repeat on deployment
hardware with representative payloads before setting latency budgets.
