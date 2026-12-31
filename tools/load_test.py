#!/usr/bin/env python3
"""Pretends to be many computers and measures how fast the server answers.

Without --interval, every client sends its next report as soon as it gets an
answer. That finds the maximum speed. With --interval 1, every client sends one
report per second, like real agents do.
"""
import argparse
import heapq
import json
import multiprocessing
import random
import resource
import selectors
import socket
import time

WARM_UP = 1.0  # seconds that are not measured


def run_clients(args, worker, count, start_line, results):
    selector = selectors.DefaultSelector()
    socks, messages, sent_at = [], [], [0.0] * count
    try:
        for i in range(count):
            sock = socket.create_connection((args.host, args.port), timeout=10)
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            sock.setblocking(False)
            selector.register(sock, selectors.EVENT_READ, i)
            socks.append(sock)
            messages.append(f"REPORT sim-{worker}-{i} {random.randint(500, 3000)} "
                            f"{random.randint(8000, 30000)}\n".encode())
    except OSError as error:
        start_line.abort()
        results.put(([], 0, f"cannot connect: {error}"))
        return
    start_line.wait()

    begin = time.perf_counter()
    measure_from, end = begin + WARM_UP, begin + WARM_UP + args.seconds
    latencies, errors = [], 0
    waiting = [False] * count
    schedule = []

    def send(i, planned):
        # Latency counts from the planned time, so delays on our side are not hidden.
        sent_at[i], waiting[i] = planned, True
        socks[i].send(messages[i])

    if args.interval:
        schedule = [(begin + random.random() * args.interval, i) for i in range(count)]
        heapq.heapify(schedule)
    else:
        for i in range(count):
            send(i, time.perf_counter())

    while (now := time.perf_counter()) < end:
        timeout = end - now
        if schedule:
            timeout = min(timeout, max(0.0, schedule[0][0] - now))
        for key, _ in selector.select(timeout):
            i = key.data
            data = socks[i].recv(4096)
            now = time.perf_counter()
            if not data or not data.startswith(b"CAUSE ") or not data.endswith(b"\n"):
                errors += 1
                selector.unregister(socks[i])
                continue
            waiting[i] = False
            if measure_from <= now < end:
                latencies.append(now - sent_at[i])
            if not args.interval:
                send(i, now)
        now = time.perf_counter()
        while schedule and schedule[0][0] <= now:
            planned, i = heapq.heappop(schedule)
            if waiting[i]:
                errors += 1  # no answer for a whole interval
            else:
                send(i, planned)
            heapq.heappush(schedule, (planned + args.interval, i))
    results.put((latencies, errors, None))


def load_test(args):
    soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    resource.setrlimit(resource.RLIMIT_NOFILE, (hard, hard))
    processes = min(args.processes, args.clients)
    results = multiprocessing.Queue()
    start_line = multiprocessing.Barrier(processes)
    children = []
    for worker in range(processes):
        count = args.clients // processes + (worker < args.clients % processes)
        child = multiprocessing.Process(target=run_clients, args=(args, worker, count, start_line, results))
        child.start()
        children.append(child)
    latencies, errors = [], 0
    for _ in children:
        part, part_errors, problem = results.get(timeout=args.seconds + 60)
        if problem:
            for child in children:
                child.terminate()
            raise SystemExit(problem)
        latencies += part
        errors += part_errors
    for child in children:
        child.join()
    latencies.sort()

    def percentile(p):
        return round(latencies[min(len(latencies) - 1, int(len(latencies) * p / 100))] * 1000, 3)

    if not latencies:
        raise SystemExit("no answers received")
    return {
        "clients": args.clients,
        "requests_per_second": round(len(latencies) / args.seconds),
        "p50_ms": percentile(50), "p95_ms": percentile(95), "p99_ms": percentile(99),
        "max_ms": round(latencies[-1] * 1000, 3),
        "errors": errors,
    }


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("--clients", type=int, default=100)
    parser.add_argument("--seconds", type=float, default=5)
    parser.add_argument("--interval", type=float, default=0, help="seconds between reports of one client")
    parser.add_argument("--processes", type=int, default=8, help="processes that create the load")
    return parser.parse_args(argv)


if __name__ == "__main__":
    print(json.dumps(load_test(parse_args()), indent=2))
