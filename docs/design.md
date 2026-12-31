# Design notes

Why LagTrace is built the way it is. For what it does and how to run it, see the [README](../README.md).

## Life of a report

1. The agent pings the router and an internet address, then sends one line:
   `REPORT gaming-pc 2100 18000` (microseconds, or `timeout`).
2. The epoll thread sees that this client has data and puts a job in the thread pool's queue.
3. A worker reads the bytes, collects them into complete lines and updates the `Monitor`.
4. The worker answers `CAUSE no lag` and asks epoll to report this client again.

## Server ([tcp_server.cpp](../src/tcp_server.cpp))

**epoll plus a thread pool.** With one thread per client, a few quiet clients would use up all threads.
Here one thread waits for everyone, and workers only get clients that have something to say.

**One worker per client.** `EPOLLONESHOT` silences a client until its worker is done. Each connection also
has a lock. epoll keeps the order in practice, but the C++ memory model does not know that, and
ThreadSanitizer reported the handover as a data race.

**Backpressure.** A worker sends what is left over before it reads more. A client that never reads its
replies is therefore not read from either, so its data cannot pile up in memory.

**Closing safely.** Linux reuses the number of a closed socket. A connection is removed from the list first
and closed afterwards, so a new client can never be mistaken for the old one.

**Shutdown.** Ctrl+C arrives through `signalfd` as a normal epoll event, so no code runs inside a signal
handler. Workers finish their jobs before the sockets are closed.

## Agent on two systems

Only three things differ between Windows and Linux: sending a ping, the network connection, and finding the
computer's name and router. Each has one small header and two implementations, such as
[ping_linux.cpp](../src/ping_linux.cpp) and [ping_windows.cpp](../src/ping_windows.cpp). CMake picks one, so
the shared code has no `#ifdef`.

- **Ping:** Linux uses an ICMP socket and Windows uses `IcmpSendEcho`. Neither needs admin rights. Windows only
  reports whole milliseconds, so the agent measures the time itself.
- **Connecting:** Windows has no time limit for `connect()`, so the agent connects in the background and waits
  at most one second.
- **Finding the router:** only on Windows. Inside WSL or a container, Linux would name a virtual router that
  always answers quickly, which would hide real problems.

## Diagnosis ([diagnosis.cpp](../src/diagnosis.cpp))

**3 of the last 5.** One slow ping means nothing, so lag needs at least 3 bad checks out of 5.

**Seen twice.** Computers report at slightly different moments. When the provider gets slow, the first
computer to notice looks like the only one with a problem. A new cause is only announced after it was
seen twice in a row, which costs about one second.

**Running totals.** The server counts how many computers are fine instead of looking at all of them for
every report. The cost per report stays about the same with 4 or 4,000 computers.

## Advice ([advice.cpp](../src/advice.cpp))

The steps depend on the measurements. A computer with a slow link to the router gets Wi-Fi advice. A
computer with a good link but slow internet gets advice about downloads and VPNs.

"Pause big downloads" comes first so often because of **bufferbloat**: when a connection is full, packets
wait in a long queue in the router or modem. It is common, quick to test, and takes nobody offline.

## Web page ([web.cpp](../src/web.cpp), [index.html](../web/index.html))

CMake puts the page inside the server program. It loads nothing from other websites, because it is needed
most when the internet is down. It has its own thread and worker, so watching it does not take a worker
away from the agents. Data only enters the page as text, never as HTML.

## Open questions

- All workers share one lock in the `Monitor`. Going from 4 to 8 workers did not make the server faster.
  The lock is one possible reason, and the load generator using the same processor is another. I have not
  measured which one matters more.
- The limits for "slow" (30 ms and 100 ms) are fixed. Learning what is normal for each home could be better.
