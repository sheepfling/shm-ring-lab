"""Two-process end-to-end IPC benchmark. Run against an installed shuttle-ipc wheel."""

import argparse
import contextlib
import importlib.metadata
import json
import math
import multiprocessing as mp
import os
from pathlib import Path
import platform
import random
import secrets
import socket
import statistics
import subprocess
import sys
import threading
import time
import traceback

from shuttle_ipc import Session, Status, WaitOptions


TRANSPORTS = ("shuttle", "shuttle-spin", "socket", "pipe")
# Workload, payload bytes, measured frames per direction, in-flight limit.
CASES = (
    ("ping", 64, 1000, 1),
    ("stream", 0, 16384, 64),
    ("stream", 64, 16384, 64),
    ("stream", 1024, 8192, 64),
    ("stream", 65536, 512, 64),
    ("stream", 1048576, 32, 8),
    ("duplex", 1024, 4096, 64),
    ("slow", 1024, 256, 16),
    ("control", 64, 500, 1),
    ("idle", 64, 1, 1),
)
# Spawned workers inherit the same settings as the parent. The spin-only
# control still uses try operations and never enters a deadline wait.
WAIT = WaitOptions(spin_us=int(os.getenv("BENCH_SPIN_US") or WaitOptions().spin_us),
                   poll_interval_us=int(os.getenv("BENCH_POLL_INTERVAL_US") or 0))
CTX = mp.get_context("spawn")
clock = time.perf_counter_ns


def peak_kib():
    if sys.platform != "win32":
        import resource
        peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
        return peak // 1024 if sys.platform == "darwin" else peak
    import ctypes as c

    class Counters(c.Structure):
        _fields_ = [("size", c.c_uint32), ("faults", c.c_uint32),
                    ("peak", c.c_size_t), ("rest", c.c_size_t * 7)]
    counters = Counters()
    counters.size = c.sizeof(counters)
    if not c.windll.psapi.GetProcessMemoryInfo(c.c_void_p(-1), c.byref(counters), counters.size):
        raise c.WinError()
    return counters.peak // 1024


def pair(kind, size, window, stack):
    if kind == "socket":
        a, b = socket.socketpair()
        for endpoint in (a, b):
            stack.callback(endpoint.close)
            if endpoint.family == socket.AF_INET:
                endpoint.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        return a, b
    if kind == "pipe":
        ar, bw = CTX.Pipe(duplex=False)
        br, aw = CTX.Pipe(duplex=False)
        for handle in (ar, aw, br, bw):
            stack.callback(handle.close)
        return (aw, ar), (bw, br)
    names = []
    for _ in range(2):
        name = "bench_" + secrets.token_hex(8)
        owner = Session.create(name, capacity=max(2, window), max_payload_bytes=max(1, size))
        stack.callback(remove, name)
        stack.enter_context(owner)
        names.append(name)
    return tuple(names), tuple(reversed(names))


def remove(name):
    if not Session.remove(name):
        raise RuntimeError(f"cleanup failed for {name}")


def channel(kind, endpoint, size, stack):
    # Size is fixed by the case. Byte streams need a token for an empty event.
    if kind == "socket":
        sock = stack.enter_context(endpoint)
        width = max(1, size)

        def read():
            data = sock.recv(width)
            if not data:
                raise EOFError
            if len(data) < width:
                chunks = [data]
                left = width - len(data)
                while left:
                    chunk = sock.recv(left)
                    if not chunk:
                        raise EOFError
                    chunks.append(chunk)
                    left -= len(chunk)
                data = b"".join(chunks)
            return data

        send = sock.sendall
    elif kind == "pipe":
        tx, rx = endpoint
        send = stack.enter_context(tx).send_bytes
        read = stack.enter_context(rx).recv_bytes
    else:
        tx, rx = (stack.enter_context(Session.open(name, wait=WAIT)) for name in endpoint)
        if tx.claim_writer() != Status.OK or rx.claim_reader() != Status.OK:
            raise RuntimeError("ring claim failed")
        spin = kind == "shuttle-spin"

        def send(data):
            if spin:
                status = tx.try_send(data)
                while status == Status.WOULD_BLOCK:
                    status = tx.try_send(data)
            else:
                status = tx.send(data, 10000)
            if status != Status.OK:
                raise RuntimeError(status)

        def read():
            if spin:
                result = rx.try_receive()
                while result.status in (Status.WOULD_BLOCK, Status.EMPTY):
                    result = rx.try_receive()
            else:
                result = rx.receive(10000)
            if result.status != Status.OK:
                raise RuntimeError(result.status)
            return result.message

        return send, read
    if size:
        return send, read

    def empty():
        if read() != b"\0":
            raise ValueError("invalid empty frame token")
        return b""

    return lambda _: send(b"\0"), empty


def check(actual, expected):
    if actual != expected:
        raise ValueError(f"payload mismatch ({len(actual)} vs {len(expected)} bytes)")


def exchange(mode, side, io, frames, credits, barrier, measured):
    send, read = io
    samples = []
    stalls = 0

    def produce():
        nonlocal stalls
        for data in frames:
            if not credits[side].acquire(False):
                stalls += 1
                credits[side].acquire()
            send(data)

    def consume():
        for data in frames:
            if mode == "slow":
                time.sleep(0.001)
            check(read(), data)
            credits[1 - side].release()

    # Start the duplex writer before timing. The peer and local reader
    # rendezvous with it so all four threads start the same phase.
    errors = []
    if mode == "duplex":
        go = threading.Event()

        def writer():
            try:
                barrier.wait()
                go.wait()
                produce()
            except BaseException as exc:
                errors.append(exc)
        thread = threading.Thread(target=writer, daemon=True)
        thread.start()

    barrier.wait()
    cpu_start = time.process_time_ns()
    start = clock()
    if mode in ("ping", "control"):
        for data in frames:
            if side == 0:
                tick = clock()
                send(data)
                check(read(), data)
                samples.append(clock() - tick)
            else:
                request = read()
                check(request, data)
                send(request)
    elif mode == "idle":
        if side == 0:
            time.sleep(0.5 if measured else 0.02)
            send(frames[0])
        else:
            check(read(), frames[0])
    elif mode == "duplex":
        go.set()
        consume()
        thread.join()
        if errors:
            raise errors[0]
    elif side == 0:
        produce()
    else:
        consume()
    stop = clock()
    cpu = time.process_time_ns() - cpu_start
    return dict(start=start, stop=stop, cpu_ns=cpu, stalls=stalls, rtt_ns=samples)


def worker(side, kind, case, endpoint, extra, credits, barrier, ready, result):
    try:
        mode, size, count, window = case
        with contextlib.ExitStack() as stack:
            io = channel(kind, endpoint, size, stack)
            # Precompute identical, ordered, full-size reference messages in each process.
            tail = bytes([0xa5]) * max(0, size - 4)
            frames = [i.to_bytes(4, "big") + tail if size else b"" for i in range(count)]
            if extra is not None:
                put, get = channel(kind, extra, 64, stack)
                if side == 0:
                    for i in range(4):
                        credits[0].acquire()
                        put(bytes([i]) * 64)
                    if credits[0].acquire(False):
                        raise ValueError("data lane did not saturate")
            ready.wait()
            warmup = min(64, count)
            exchange(mode, side, io, frames[:warmup], credits, barrier, False)
            metrics = exchange(mode, side, io, frames, credits, barrier, True)
            ready.wait()
            if extra is not None and side == 1:
                for i in range(4):
                    check(get(), bytes([i]) * 64)
                    credits[0].release()
            metrics["peak_kib"] = peak_kib()
            result.send(metrics)
    except BaseException:
        result.send({"error": traceback.format_exc()})
        raise
    finally:
        result.close()


def trial(kind, case):
    mode, size, count, window = case
    start = clock()
    with contextlib.ExitStack() as stack:
        endpoints = pair(kind, size, window, stack)
        extra = pair(kind, 64, 4, stack) if mode == "control" else (None, None)
        credits = [CTX.BoundedSemaphore(4 if mode == "control" else window) for _ in range(2)]
        barrier = CTX.Barrier(4 if mode == "duplex" else 2, timeout=90)
        ready = CTX.Barrier(2, timeout=90)
        procs, results = [], []
        deadline = time.monotonic() + 100
        try:
            for side in (0, 1):
                reader, writer = CTX.Pipe(False)
                stack.callback(reader.close)
                stack.callback(writer.close)
                proc = CTX.Process(target=worker, args=(side, kind, case, endpoints[side],
                                                       extra[side], credits, barrier, ready, writer))
                proc.start()
                procs.append(proc)
                writer.close()
                results.append(reader)
            peers = []
            for reader in results:
                if not reader.poll(max(0, deadline - time.monotonic())):
                    raise TimeoutError("IPC benchmark exceeded watchdog")
                report = reader.recv()
                if "error" in report:
                    raise RuntimeError(report["error"])
                peers.append(report)
            for proc in procs:
                proc.join(5)
                if proc.exitcode != 0:
                    raise RuntimeError(f"benchmark peer exit {proc.exitcode}")
        finally:
            for proc in procs:
                if proc.is_alive():
                    proc.kill()
                    proc.join(5)
                proc.close()

    elapsed = max(p["stop"] for p in peers) - min(p["start"] for p in peers)
    cpu = sum(p["cpu_ns"] for p in peers)
    delivered = count * (2 if mode in ("ping", "control", "duplex") else 1)
    return dict(transport=kind, mode=mode, size=size, count=count, warmup=min(64, count),
                window=window, elapsed_ns=elapsed, total_ns=clock() - start, delivered=delivered,
                messages_s=delivered * 1e9 / elapsed, mib_s=delivered * size * 1e9 / elapsed / 2**20,
                cpu_pct=cpu * 100 / elapsed, peak_kib=max(p["peak_kib"] for p in peers),
                credit_stalls=sum(p["stalls"] for p in peers), peers=peers)


def summarize(rows):
    groups = {}
    for row in rows:
        key = (row["mode"], row["size"], row["transport"])
        groups.setdefault(key, []).append(row)
    summary = []
    for (mode, size, kind), group in sorted(groups.items()):
        item = dict(mode=mode, size=size, transport=kind, trials=len(group))
        for key in ("messages_s", "mib_s", "cpu_pct", "peak_kib", "credit_stalls"):
            item[key] = statistics.median(row[key] for row in group)
        if mode in ("ping", "control"):
            for p in (50, 95, 99):
                item[f"p{p}_us"] = statistics.median(
                    sorted(row["peers"][0]["rtt_ns"])[math.ceil(row["count"] * p / 100) - 1]
                    for row in group) / 1000
        summary.append(item)
    return summary


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--trials", type=int, default=5)
    parser.add_argument("--smoke", action="store_true")
    args = parser.parse_args()
    if not args.smoke and args.trials < 5:
        parser.error("at least five trials required")
    args.out.mkdir(parents=True, exist_ok=False)
    cpu = platform.processor()
    if sys.platform.startswith("linux"):
        cpu = next((line.split(":", 1)[1].strip() for line in Path("/proc/cpuinfo").read_text().splitlines()
                    if line.startswith("model name")), cpu)
    elif sys.platform == "darwin":
        cpu = subprocess.check_output(["sysctl", "-n", "machdep.cpu.brand_string"], text=True).strip()
    metadata = dict(platform=platform.platform(), cpu=cpu, machine=platform.machine(),
                    logical_cpus=os.cpu_count(), python=sys.version, version=importlib.metadata.version("shuttle-ipc"),
                    spin_us=WAIT.spin_us, poll_interval_us=WAIT.poll_interval_us,
                    revision=os.getenv("GITHUB_SHA"), source=os.getenv("BENCH_SOURCE"),
                    socket_family="AF_INET" if sys.platform == "win32" else "AF_UNIX",
                    trials=1 if args.smoke else args.trials, seed=4104, smoke=args.smoke)
    (args.out / "host.json").write_text(json.dumps(metadata, indent=2))
    print(metadata, flush=True)
    rng = random.Random(metadata["seed"])
    rows = []
    with (args.out / "trials.jsonl").open("w") as log:
        for rep in range(1 if args.smoke else args.trials):
            order = list(CASES)
            rng.shuffle(order)
            for mode, size, count, window in order:
                kinds = list(TRANSPORTS)
                rng.shuffle(kinds)
                for kind in kinds:
                    print(rep, mode, size, kind, flush=True)
                    row = trial(kind, (mode, size, min(count, 16) if args.smoke else count, window))
                    row["rep"] = rep
                    rows.append(row)
                    print(json.dumps(row), file=log, flush=True)
    (args.out / "summary.json").write_text(json.dumps(summarize(rows), indent=2))


if __name__ == "__main__":
    main()
