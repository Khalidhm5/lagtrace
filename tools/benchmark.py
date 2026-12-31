#!/usr/bin/env python3
"""Runs all load tests and writes docs/benchmark.json and docs/benchmark.png.

Usage: tools/benchmark.py BUILD_FOLDER
"""
import json
import pathlib
import statistics
import subprocess
import sys
import time

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

from load_test import load_test, parse_args

ROOT = pathlib.Path(__file__).resolve().parent.parent
PORT = 9050
ROUNDS = 3


def measure(build, workers, clients, interval=0.0):
    """Runs one test three times with a fresh server and returns the middle result."""
    runs = []
    for _ in range(ROUNDS):
        server = subprocess.Popen([f"{build}/lagtrace_server", "--port", str(PORT), "--workers", str(workers),
                                   "--log", "0", "--web-port", "0"], stdout=subprocess.DEVNULL)
        try:
            time.sleep(0.3)
            runs.append(load_test(parse_args(["--port", str(PORT), "--clients", str(clients),
                                              "--interval", str(interval)])))
        finally:
            server.terminate()
            if server.wait(timeout=10) != 0:
                raise SystemExit("the server did not stop cleanly")
    runs.sort(key=lambda run: run["requests_per_second"] if not interval else run["p99_ms"])
    result = dict(runs[ROUNDS // 2], workers=workers, interval=interval,
                  all_runs_rps=[run["requests_per_second"] for run in runs],
                  all_runs_p99_ms=[run["p99_ms"] for run in runs],
                  errors=sum(run["errors"] for run in runs))
    print(json.dumps(result), flush=True)
    return result


def chart(results):
    figure, (left, right) = plt.subplots(1, 2, figsize=(11, 4))
    by_clients = results["max_speed_by_clients"]
    labels = [str(r["clients"]) for r in by_clients]
    bars = left.bar(labels, [r["requests_per_second"] / 1000 for r in by_clients], color="#2a78d6", width=0.6)
    left.bar_label(bars, fmt="%.0fk")
    left.set(title="Answers per second at full speed", xlabel="connected clients", ylabel="thousands per second")

    realistic = results["one_report_per_second"]
    labels = [str(r["clients"]) for r in realistic]
    right.plot(labels, [r["p99_ms"] for r in realistic], marker="o", color="#eb6834", label="99% are faster than")
    right.plot(labels, [r["p50_ms"] for r in realistic], marker="o", color="#2a78d6", label="half are faster than")
    right.set(title="Answer time, one report per second each", xlabel="connected clients", ylabel="milliseconds")
    right.set_ylim(bottom=0)
    right.legend(frameon=False)
    for axis in (left, right):
        axis.spines[["top", "right"]].set_visible(False)
    figure.tight_layout()
    figure.savefig(ROOT / "docs" / "benchmark.png", dpi=150)


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    build = sys.argv[1]
    results = {
        "max_speed_by_clients": [measure(build, 4, clients) for clients in (1, 10, 100, 1000)],
        "max_speed_by_workers": [measure(build, workers, 100) for workers in (1, 2, 4, 8)],
        "one_report_per_second": [measure(build, 4, clients, 1.0) for clients in (100, 500, 1000, 4000)],
    }
    (ROOT / "docs").mkdir(exist_ok=True)
    (ROOT / "docs" / "benchmark.json").write_text(json.dumps(results, indent=2) + "\n")
    chart(results)


if __name__ == "__main__":
    main()
