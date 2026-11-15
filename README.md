
# sysmon

A lightweight, multi-process Linux system monitor written in C.  
The application collects system metrics from the Linux `/proc` filesystem and aggregates them into a periodic terminal report.

## Architecture

The system consists of four independent processes:

| Component | Description |
|-----------|-------------|
| `mem_sensor` | Collects RAM and swap metrics from `/proc/meminfo`. |
| `cpu_sensor` | Reads 1, 5, and 15-minute load averages from `/proc/loadavg`. |
| `proc_sensor` | Counts active processes by scanning numeric PID entries in `/proc`. |
| `sysmond` | Reads sensor output files and displays a unified system status report. |

Each sensor writes its metrics to a separate file under `/tmp/sysmon/`. The central monitor reads these files every 5 seconds.

## Project Structure

```text
sysmon/
├── src/
│   ├── mem_sensor.c
│   ├── cpu_sensor.c
│   ├── proc_sensor.c
│   └── sysmond.c
├── Makefile
├── README.md
└── README.he.md
```

Compiled executables are generated in `bin/`.

## Build

**Requirements:** Linux, GCC, GNU Make.

```bash
make
```

To remove compiled binaries:

```bash
make clean
```

## Usage

Create the data directory:

```bash
mkdir -p /tmp/sysmon
```

Start the sensors:

```bash
./bin/mem_sensor &
./bin/cpu_sensor &
./bin/proc_sensor &
```

Run the central monitor:

```bash
./bin/sysmond
```

The monitor prints an updated report every 5 seconds.

Sensor data can also be inspected directly:

```bash
cat /tmp/sysmon/mem.dat
cat /tmp/sysmon/cpu.dat
cat /tmp/sysmon/proc.dat
```

## Implementation Details

- Independent processes with file-based data exchange.
- Periodic metric collection using Linux procfs.
- Temporary files and atomic `rename()` operations for publishing snapshots.
- Error handling for file and directory operations.
- Graceful shutdown on `SIGINT`.
