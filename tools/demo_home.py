#!/usr/bin/env python3
"""Sends made-up reports for three computers, so the demo shows some lag.

Goes through all kinds of lag, 40 seconds each, and starts again.
Usage: tools/demo_home.py [HOST] [PORT] [FIRST_PHASE]
"""
import random
import socket
import sys
import time

COMPUTERS = ("gaming-pc", "laptop", "living-room-tv")
PHASES = ("fine", "laptop Wi-Fi is bad", "internet is slow", "fine", "router is overloaded", "internet is down")
PHASE_SECONDS = 40


def report(name, phase):
    router = random.uniform(0.5, 3)
    if phase == "router is overloaded" or (phase == "laptop Wi-Fi is bad" and name == "laptop"):
        router += random.uniform(60, 120)
    internet = router + random.uniform(8, 15)
    if phase == "internet is slow":
        internet += random.uniform(120, 220)
    answer = "timeout" if phase == "internet is down" else f"{internet * 1000:.0f}"
    return f"REPORT {name} {router * 1000:.0f} {answer}\n".encode()


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 9000
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    while True:
        try:
            links = {name: socket.create_connection((host, port), timeout=5) for name in COMPUTERS}
            start, last_phase = time.monotonic(), None
            while True:
                phase = PHASES[(first + int((time.monotonic() - start) / PHASE_SECONDS)) % len(PHASES)]
                if phase != last_phase:
                    print("Pretending:", phase, flush=True)
                    last_phase = phase
                for name, link in links.items():
                    link.sendall(report(name, phase))
                    if not link.recv(4096):
                        raise ConnectionError("server hung up")
                time.sleep(1)
        except OSError as error:
            print("Trying again soon:", error, flush=True)
            time.sleep(2)


if __name__ == "__main__":
    main()
