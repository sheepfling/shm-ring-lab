# Shuttle wait policy comparison

[Paired benchmark jobs](https://github.com/sheepfling/shm-ring-lab/actions/runs/52590856068) · [All medians](results/2026-12-29/waits/measurements.md) · [Raw trials](results/2026-12-29/waits)

Each cell reads **original 1 ms polling → 50 µs spin then OS wait**.
The hosted jobs ran both builds sequentially on the same x86-64 machine.
The Windows 11 row uses a separate earlier local baseline. All results
measure the Python API with two worker processes.

## 64-byte round trips in microseconds

| Host | p50 | p95 | p99 | Control p50 |
|---|---:|---:|---:|---:|
| Linux | 1,071.87 → 11.01 | 1,077.94 → 16.65 | 1,110.32 → 24.07 | 1,071.53 → 14.03 |
| Windows Server | 15,990.30 → 21.20 | 31,732.80 → 46.60 | 31,907.10 → 59.10 | 16,005.50 → 22.90 |
| macOS Intel | 2,480.30 → 34.69 | 5,746.87 → 96.57 | 8,491.56 → 192.71 | 2,335.49 → 30.60 |
| Windows 11 (local) | 31,505.40 → 27.80 | 32,077.20 → 56.10 | 32,199.70 → 80.30 | 31,518.50 → 27.10 |

The default median fell by factors of 97 on Linux, 754 on Windows Server
and 72 on Intel macOS. In the second pass, Shuttle beat the socket and
pipe medians on each hosted machine. Sockets still had lower p99 latency
on Windows Server (46.7 µs) and macOS (176.9 µs). On the separate Windows
11 machine, sockets and pipes both had lower medians than Shuttle.
Control measures round trips on an independent lane with a full data window.

## CPU as a percentage of one core

| Host | Idle | Continuous round trips |
|---|---:|---:|
| Linux | 0.78 → 0.05 | 3.48 → 199.93 |
| Windows Server | 0.00 → 0.00 | Unresolved |
| macOS Intel | 3.43 → 0.06 | 12.91 → 192.18 |
| Windows 11 (local) | 0.00 → 0.00 | Unresolved |

Each value sums both workers over the measured interval. The idle receiver
waited 500 ms for one wakeup. A Windows zero is below the timer's resolution.
Short Windows trials can span too few CPU clock ticks to support a comparison.
Continuous round trips do much more work per second after the change.
These utilization numbers do not measure CPU time per message.

## Throughput in MiB/s

| Host | 1 KiB stream | 64 KiB stream | 1 MiB stream | 1 KiB duplex |
|---|---:|---:|---:|---:|
| Linux | 34.7 → 264.1 | 1,313.1 → 4,730.7 | 1,006.8 → 985.2 | 55.7 → 87.7 |
| Windows Server | 132.1 → 183.2 | 2,629.4 → 2,651.3 | 1,410.9 → 1,588.8 | 70.1 → 77.4 |
| macOS Intel | 10.6 → 64.4 | 540.6 → 1,470.3 | 1,193.5 → 486.2 | 18.9 → 42.4 |
| Windows 11 (local) | 109.9 → 131.9 | 1,507.7 → 3,661.1 | 1,383.8 → 2,057.9 | 127.7 → 180.6 |

The 1 KiB stream and duplex medians rose on all hosts. Sockets still
led 1 KiB duplex throughput everywhere. At 1 MiB the Intel Mac showed
a **59% drop** for Shuttle. Its five after trials measured 395, 486, 356,
1,207 and 1,229 MiB/s compared with an original range of 1,031 to 1,473
MiB/s. Even the lower median exceeded the second-pass socket (109 MiB/s)
and pipe (339 MiB/s) medians. Keep the old policy available while testing
large messages on target hardware. This experiment cannot attribute that
drop to any single part of the wait path.

## Choosing a policy

- Use the default for short bursts when a peer can respond within tens of
  microseconds. This can occupy both cores during continuous ping-pong.
- Use `spin_us=0` to park immediately. Consider this for mostly idle control
  paths or when CPU is scarce.
- Set `spin_us=0` and `poll_interval_us=1000` for periodic 1 ms retries.
  The baseline above used the actual previous binary, including its original
  lock contention behavior.

On the local Windows 11 machine, a separate five-trial run with zero spin
gave a 20.3 µs median round trip versus 27.8 µs with the default. The p99
was similar (81.1 versus 80.3 µs), while 1 KiB duplex throughput fell from
180.6 to 162.9 MiB/s. Both idle readings were below CPU timer resolution.
This is evidence for testing per-lane settings on the target machine.

See the [C++ API and OS support](../docs/protocol-v1.md#configuring-deadline-waits)
and [Python examples](../bindings/python/README.md#tune-waits-per-handle).
Use matching native builds on both ends. Wait settings are independent for
each handle, including the two directions of a duplex connection.

## Reproduction and limitations

The [workflow](../.github/workflows/benchmarks.yml) installed the original
wheel from `a1d5f3e` and then force-installed the new wheel from `9d70f4d`
on merge ref `8386836`. In each host file, `source` identifies the code and
`revision` is the workflow merge ref shared by both passes. The two versions
used different installations of the same package version (0.1.1).

Both hosted passes used four logical CPUs per job. Linux used CPython
3.12.16, GCC 15.2 and CMake 4.5.1. Windows Server 2025 used CPython
3.12.10, MSVC 19.52 and CMake 4.5.0. macOS 15.8.3 Intel used CPython
3.12.10, Apple Clang 17 and CMake 4.4.3. The [local Windows baseline](results/2026-12-29/local-windows)
and both later local runs used Python 3.12.13, MSVC 19.51 and CMake
4.3.4 on the same 32-thread Windows 11 machine.

Each pass used the same [workloads and validation](README.md#what-the-numbers-measure),
seed and order. All 200 trials in each pass completed with 1,059,060 measured
deliveries. Numbers are medians over five trials, including the median of
each run's nearest-rank latency percentile. Both passes also measured the
socket, pipe and busy-loop controls. The fixed order, scheduler noise and
short bursts limit causal claims. A 1 MiB trial sends only 32 frames.

To reproduce this suite, choose `original-comparison` in the IPC benchmarks
workflow and leave the other inputs at their defaults. To change the
second pass, set its `spin_us` and `poll_interval_us` inputs. For a local
run, the [measurement command](README.md#reproduce-a-run) accepts the
environment variables `BENCH_SPIN_US` and `BENCH_POLL_INTERVAL_US`.
The library itself reads explicit options only. To inspect an archived pair
with the updated binding installed, run the following from the repo root.

```sh
python benchmarks/report.py benchmarks/results/2026-12-29/waits/linux/before benchmarks/results/2026-12-29/waits/linux/after
```
