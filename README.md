# Sensor telemetry server (C++20)

A multithreaded TCP server that keeps the latest temperature of each machine and prints alerts above 90.0. Linux only.

## Protocol
One command per line, on `127.0.0.1:9000`:

| Request | Reply |
|---|---|
| `DATA <machine> <temperature>` | none |
| `GET <machine>` | `OK <temperature>` or `NOT_FOUND` |
| invalid line | `ERROR` |

Machine IDs are 0-9999. Lines over 256 bytes disconnect the client.

## Design
```
client --> client thread --> SensorStore (shared_mutex) <-- GET
                |
                +-- hot readings --> BlockingQueue (1024) --> alert workers --> stdout
accept thread --> one std::jthread per client (max 128)
```
- The store is updated before the next command is read, so a `GET` sees the `DATA` sent before it.
- Sequence numbers stop an older reading from overwriting a newer one.
- A client that stops reading is dropped after a 1 s send timeout.
- Shutdown: stop accepting, stop client threads, drain the queue, stop workers.

## Build, run, test
```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/sensor_server [port] [workers]
printf 'DATA 1 25\nGET 1\n' | nc -q 1 127.0.0.1 9000
```
Needs CMake 3.20+ and GCC 13 or newer (tested with 13.3). GoogleTest is downloaded if not installed.

## Sanitizers
```bash
cmake -S . -B build-asan -DSANITIZE=address,undefined
cmake -S . -B build-tsan -DSANITIZE=thread
```
Build and run `ctest` in each. All 14 tests passed three times in a row under both.

## Benchmark
`./build/sensor_bench [round_trips]`. A round trip is `DATA` + `GET`; latency is measured per round trip.
The load generator runs in the same process as the server, over loopback.

Measured on a **single-core** virtual machine (Intel Xeon 2.10 GHz), GCC 13.3, RelWithDebInfo, 64,000 round trips, one representative run of three:

| workers | clients | commands/s | avg us | p99 us |
|---|---|---|---|---|
| 1 | 1 | 325927 | 6.1 | 13.9 |
| 1 | 8 | 280399 | 56.8 | 122.7 |
| 1 | 64 | 228983 | 541.8 | 1443.6 |
| 2 | 1 | 330732 | 6.0 | 13.2 |
| 2 | 8 | 272367 | 58.2 | 118.3 |
| 2 | 64 | 224858 | 548.0 | 1455.4 |
| 4 | 1 | 326260 | 6.1 | 12.7 |
| 4 | 8 | 274720 | 57.7 | 120.5 |
| 4 | 64 | 227088 | 543.9 | 1427.5 |
| 8 | 1 | 322756 | 6.1 | 14.4 |
| 8 | 8 | 267913 | 59.2 | 134.6 |
| 8 | 64 | 216783 | 572.2 | 1650.9 |

**Reading the results:** worker count makes no meaningful difference. Workers only handle alerts, and this load raises none.
Latency grows with the number of clients because they all share one core. These numbers say nothing about multi-core scaling.

## Profiling with perf
```bash
perf record -g ./build/sensor_bench 200000
perf report
```

## Limitations
- One thread per client; `epoll` would scale further.
- No authentication or encryption; loopback only.
- If stdout stops being read, a flood of alerts fills the queue and blocks producers, including at shutdown.
