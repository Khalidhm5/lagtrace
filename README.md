<div align="center">

# LagTrace

**Finds out why your internet is lagging, and tells you how to fix it.**

![C++17](https://img.shields.io/badge/C%2B%2B-17-00463c)
![Agent for Windows and Linux](https://img.shields.io/badge/agent-Windows%20%7C%20Linux-00463c)
![Server for Linux](https://img.shields.io/badge/server-Linux-00463c)

![LagTrace noticing that the laptop's Wi-Fi is slow, then that the internet is slow for everyone](docs/demo.gif)

<sub>The built-in demo with three made-up computers.</sub>

</div>

When a game or call lags, the cause can be your computer, your Wi-Fi, your router or your provider.
LagTrace measures all of them once a second, on every computer in your home. By comparing the computers,
it finds the likely cause and shows what to try first.

- **Fast:** about 196,000 reports per second, or 4,000 computers reporting every second with 99% of
  answers within 1.7 ms ([how this was measured](#performance))
- **From scratch:** C++17, POSIX sockets, epoll and a hand-written thread pool, with no networking libraries
- **Tested with real lag:** a simulated home network delays and drops real packets
- **Runs where people play:** the agent is a single 1 MB program for Windows that needs no installation and
  no admin rights. It also runs on Linux.
- **Works offline:** the live page is built into the server and loads nothing from the internet

## Try the demo

You only need Docker.

```bash
git clone https://github.com/Khalidhm5/lagtrace.git
cd lagtrace
docker compose up --build
```

Open **http://localhost:8080**. The demo goes through every kind of lag, 40 seconds each.

<details>
<summary>See the whole page</summary>

![The whole LagTrace page with advice, charts, computers and events](docs/page.png)

</details>

## How it works

```mermaid
flowchart LR
    A["Agents<br>one per computer"] -- "TCP" --> E["epoll thread<br>waits for everyone"]
    E --> W["Thread pool<br>4 workers"]
    W --> M["Monitor<br>finds the cause"]
    M --> P["Live web page<br>with advice"]
    M --> X["Prometheus<br>metrics"]
```

One thread waits for all clients with `epoll`, and a small pool of workers handles those that sent
something. Quiet clients cost no thread, so 4 workers can serve thousands of connections. The
[design notes](docs/design.md) explain partial reads and writes, backpressure, clean shutdown and the
threading bug that ThreadSanitizer found.

**How it finds the cause**

| To the router | To the internet | Other computers | Likely cause | First thing to try |
|---|---|---|---|---|
| slow | any | fine | this computer or its Wi-Fi | Plug it in with a cable |
| fast | slow | fine | this computer | Pause its downloads, then turn off the VPN |
| slow | any | also slow | the router or home Wi-Fi | Pause big downloads, then restart the router |
| fast | slow | also slow | the internet provider | Pause big downloads. If that helps, turn on SQM or QoS |
| fast | no reply | no reply | the internet provider | Check for an outage using mobile data |

Slow means over 30 ms to the router or over 100 ms to the internet, in at least 3 of the last 5 checks.

## Build from source

On Ubuntu or Debian:

```bash
sudo apt install g++ cmake make libgtest-dev
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure
```

Start the server, then an agent in a second terminal. Use the address of your own router.

```bash
build/lagtrace_server
build/lagtrace_agent --router 192.168.0.1 --server 127.0.0.1
```

The page is at http://localhost:8080. To watch more computers, start the server with `--bind 0.0.0.0` and
run an agent on each one with `--server` set to the server's address. Only do this on a network you trust.

### Windows agent

The server needs Linux, for example WSL2. The agent also runs directly on Windows and finds your router by
itself. Build it on Ubuntu:

```bash
sudo apt install g++-mingw-w64-x86-64-posix
cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=cmake/windows.cmake -DBUILD_TESTING=OFF
cmake --build build-windows -j
```

Then run it on Windows. Without `--server` it works alone and prints its advice in the window.

```powershell
.\lagtrace_agent.exe --server 127.0.0.1
```

Windows may warn about an unknown publisher, because the program is not signed.

### Grafana

`docker compose --profile grafana up --build` adds Prometheus and Grafana to the demo, at
http://localhost:3000/d/lagtrace.

## Testing

| What | How |
|---|---|
| 60 unit and integration tests | GoogleTest, including split messages, sudden disconnects, clients that never read, and shutdown under load |
| Windows | 29 of these tests cover the agent and also run on Windows |
| Threading and memory bugs | Every test repeated 50 times with ThreadSanitizer, and with AddressSanitizer + UBSan |
| Real lag | `sudo bash tools/home_network_test.sh build` builds two computers, a router and an internet from network namespaces, then adds delay and packet loss with `tc netem` |
| Random input | `fuzz/fuzz_input.cpp` with libFuzzer, over a million inputs without a crash |

## Performance

![Bar chart of answers per second and line chart of answer times](docs/benchmark.png)

| Clients at full speed | Answers per second | Half within | 99% within |
|---:|---:|---:|---:|
| 1 | 7,683 | 0.13 ms | 0.19 ms |
| 10 | 65,288 | 0.15 ms | 0.25 ms |
| 100 | 195,773 | 0.51 ms | 0.77 ms |
| 1,000 | 143,608 | 6.84 ms | 10.45 ms |

More workers are not always faster. With 100 clients:

| Workers | 1 | 2 | 4 | 8 |
|---|---:|---:|---:|---:|
| Answers per second | 34,479 | 107,298 | 193,091 | 173,819 |

**Setup:** Intel i9-9900K (8 cores, 16 threads), Ubuntu 26.04 in WSL2 on Windows 11, GCC 15.2, Release
build, 4 workers unless stated. Each number is the middle one of three 5-second runs, with no errors in any
run. The Python load generator ran **on the same computer** and competed with the server for the processor,
so results over a real network will differ.

To repeat it, install `python3-matplotlib` and run `python3 tools/benchmark.py build`. All results are in
[benchmark.json](docs/benchmark.json).

## Known limits

- It names the *likely* cause. For example, some routers answer pings slowly when nothing is wrong.
- The advice is general. It cannot see your Wi-Fi signal or which program is downloading.
- It assumes that all computers use the same router.
- Comparing several computers was tested in the simulated home network, not yet with two physical computers.
- There is no login and no encryption. See [SECURITY.md](SECURITY.md).
- The server runs on Linux only, and everything uses IPv4. In WSL2, other computers cannot reach the server without extra Windows
  network settings.

## Copyright

© 2026 Khalidhm5. This is a portfolio project. You are welcome to read the code and try the demo, but it is
not licensed for reuse.
