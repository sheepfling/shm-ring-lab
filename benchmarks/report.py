"""Render a complete compare.py run as Markdown, including archived trials."""

import argparse
from collections import Counter
import gzip
import json
from pathlib import Path
import statistics

from compare import CASES, ECHOES, TRANSPORTS, WAIT_CASES, WAIT_POLICIES, summarize


def load_run(path):
    host = json.loads((path / "host.json").read_text())
    if host["smoke"] or host["trials"] < 5:
        raise ValueError(f"{path}: need at least five full repetitions")
    raw = path / "trials.jsonl"
    with (raw.open() if raw.exists() else gzip.open(raw.with_suffix(".jsonl.gz"), "rt")) as f:
        rows = [json.loads(line) for line in f]
    cases, transports = CASES, TRANSPORTS
    if "wait_policies" in host:
        cases, transports = WAIT_CASES, tuple(WAIT_POLICIES)
        for name, w in WAIT_POLICIES.items():
            if host["wait_policies"].get(name) != dict(notification=w.notification, spin_us=w.spin_us,
                                                      poll_interval_us=w.poll_interval_us):
                raise ValueError(f"{path}: inconsistent wait settings for {name}")
        for r in rows:
            if r["wait_calls"] != sum(p["wait_calls"] for p in r["peers"]):
                raise ValueError(f"{path}: inconsistent wait counts")
    expected = Counter((rep, *case, transport) for rep in range(host["trials"])
                       for case in cases for transport in transports)
    actual = Counter((r["rep"], r["mode"], r["size"], r["count"], r["window"], r["transport"])
                     for r in rows)
    if actual != expected:
        raise ValueError(f"{path}: missing, unexpected or duplicate trials")
    for r in rows:
        count, mode = r["count"], r["mode"]
        delivered = count * (2 if mode in ECHOES or mode == "duplex" else 1)
        samples = count if mode in ECHOES else 0
        if (r["delivered"] != delivered or r["warmup"] != min(64, count)
                or [len(p["rtt_ns"]) for p in r["peers"]] != [samples, 0]):
            raise ValueError(f"{path}: inconsistent frame or timing counts")
    return host, rows


def report(path):
    host, rows = load_run(path)
    label = path.name
    if label in ("before", "after", "park") and path.parent.name:
        label = f"{path.parent.name} / {label}"
    print(f"## {label} ({host['trials']} trials per case)\n")
    if "wait_policies" in host:
        print("Transport labels give the backend and spin budget in microseconds. "
              "Poll uses 1 ms retries. Waits count post-spin attempts by both workers. "
              "Paced RTT excludes the requested 2 ms pause.\n")
    if "spin_us" in host:
        print(f"{host.get('notification', 'Shuttle')} spin budget {host['spin_us']} us, "
              f"poll interval {host['poll_interval_us']} us "
              "(zero selects notifications).\n")
    waits = " Waits |" if "wait_policies" in host else ""
    print("| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) "
          "| CPU % | Peak MiB | Stalls | Time ms |" + waits)
    print("|---|---:|---|---:|---:|---:|---:|---:|---:|---:|" + ("---:|" if waits else ""))
    for item in summarize(rows):
        mode, size, kind = item["mode"], item["size"], item["transport"]
        elapsed = statistics.median(r["elapsed_ns"] for r in rows
                                    if (r["mode"], r["size"], r["transport"]) ==
                                    (mode, size, kind)) / 1e6
        latency = " / ".join(f"{item[key]:.2f}" for key in ("p50_us", "p95_us", "p99_us")
                             if key in item) or "-"
        rate = "-" if mode == "idle" else f"{item['messages_s']:,.0f}"
        bandwidth = "-" if not size or mode == "idle" else f"{item['mib_s']:,.2f}"
        stalls = item["credit_stalls"] if mode in ("duplex", "stream", "slow") else "-"
        cpu = f"{item['cpu_pct']:.2f}"
        if host["platform"].startswith("Windows") and elapsed < 150:
            cpu += " (low resolution)"
        calls = f" {item['wait_calls']} |" if waits else ""
        print(f"| {mode} | {size} | {kind} | {rate} | {bandwidth} | {latency} | "
              f"{cpu} | {item['peak_kib'] / 1024:.1f} | {stalls} | {elapsed:,.2f} |{calls}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", type=Path)
    args = parser.parse_args()
    print("# IPC measurements\n")
    print("All columns show medians. CPU uses one core as 100%. "
          "Windows cases under 150 ms are flagged for coarse CPU timing. "
          "Peak memory is the larger worker peak. Stalls count waits for application credits.\n")
    for index, run in enumerate(args.runs):
        if index:
            print()
        report(run)
