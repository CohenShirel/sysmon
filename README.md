
# sysmon

A lightweight Linux system monitoring tool written in C, using a multi-process architecture and file-based communication.

The system collects memory metrics, CPU load averages, and process statistics from Linux `/proc` and displays them in a periodic terminal report.

## Components

| Component | Description |
|-----------|-------------|
| `mem_sensor` | Reads total, free, and available memory, along with swap statistics, from `/proc/meminfo`. |
| `cpu_sensor` | Collects system load averages over 1, 5, and 15 minutes from `/proc/loadavg`. |
| `proc_sensor` | Counts active processes by scanning numeric PID entries under `/proc`. |
| `sysmond` | Reads the sensor data files and prints a consolidated system status report. |

Each sensor runs independently and updates its output file every 5 seconds.

## Project Structure

```text
sysmon/
├── src/
│   ├── mem_sensor.c
│   ├── cpu_sensor.c
│   ├── proc_sensor.c
│   └── sysmond.c
├── Makefile
├── .gitignore
└── README.md
```

The `bin/` directory is generated during compilation and excluded from Git.

## Build

Requirements: Linux, GCC, and GNU Make.

```bash
make
```

To remove compiled executables:

```bash
make clean
```

## Usage

Create the data directory:

```bash
mkdir -p /tmp/sysmon
```

Start the sensors in the background:

```bash
./bin/mem_sensor &
./bin/cpu_sensor &
./bin/proc_sensor &
```

Run the central monitor:

```bash
./bin/sysmond
```

The monitor reads the following files and prints a report approximately every 5 seconds:

- `/tmp/sysmon/mem.dat`
- `/tmp/sysmon/cpu.dat`
- `/tmp/sysmon/proc.dat`

To inspect the collected data:

```bash
cat /tmp/sysmon/*.dat
```

## Implementation

- Independent Linux processes with file-based data exchange.
- System metrics collected through the `/proc` filesystem.
- Temporary files and atomic `rename()` operations for publishing complete snapshots.
- File I/O error handling and resource cleanup.
- Signal handling for graceful termination with `SIGINT`.
- Modular build configuration using GNU Make.

