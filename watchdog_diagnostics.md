# sysmond Phase 3B - Watchdog Diagnostics Report

Environment: Oracle Linux VM (x86_64), gcc, branch `phase3b` (from `phase3`).

---

## Watchdog design

All the changes are in `src/sysmond.c`. `inc/sysmon_ipc.h` and the sensors
are the same as in phase 3.

| Requirement | How it is done |
|-------------|----------------|
| Per-sensor tracking | `Sensor` struct for each sensor: name, PID, read fd, restart count, time of last data |
| Crash detection | `read()` returns 0 (EOF) in the main loop -> `check_sensor()` |
| Reaping | `waitpid(pid, &status, WNOHANG)`; `WIFSIGNALED` / `WIFEXITED` give the reason, shown as "Last recovery: ..." with `Restart Count` on the dashboard |
| mem_sensor recovery | close the old read fd, new `pipe()`, new `mem_sensor` gets the new write end in `argv[1]` |
| cpu/proc recovery | the FIFO read fd stays open, only a new sensor is started |
| No fd leaks | every child closes all of sysmond's read fds before `execve()` |
| Not blocking others | FIFOs opened with `O_RDONLY \| O_NONBLOCK`; the mem pipe read paces the loop (1 s) |
| Clean shutdown | sensors ignore `SIGINT` (stays after `execve`), so Ctrl+C reaches only sysmond; `stop` is checked before any restart |

An EOF on a FIFO only means "no writer right now". A sensor that was just
restarted and did not open the FIFO yet looks the same, so `sysmond` restarts a
sensor only when `waitpid()` confirms that the child ended.

Only the phase 3 system calls are used: `fork`, `execve`, `pipe`, `mkfifo`,
`open`, `read`, `write`, `close`, `unlink`, `signal`, `kill`, `waitpid`.

---

## Prerequisites check

```bash
git switch phase3b
make clean && make
ps -ef | grep bin/
ls -l /tmp/sysmon_*.fifo
```

- The build has zero warnings with `-Wall -Wextra -Werror -Iinc`.
- No sensors, no zombies and no FIFO files before the test.

![prerequisites](screenshots/3b-00-prerequisites.png)

---

## Experiment 1: Anonymous pipe inode replacement

```bash
ps -ef | grep bin/
ls -l /proc/<sysmond_pid>/fd
kill -9 <mem_sensor_pid>
ps -ef | grep bin/
ls -l /proc/<sysmond_pid>/fd
```

| sysmond fd | Before | After `kill -9 mem_sensor` |
|------------|--------|----------------------------|
| 3 | `pipe:[237733]` | `pipe:[235301]` |
| 4 | `/tmp/sysmon_cpu.fifo` | `/tmp/sysmon_cpu.fifo` |
| 5 | `/tmp/sysmon_proc.fifo` | `/tmp/sysmon_proc.fifo` |

```
Memory:
  pid 75165 | every 1 s | Restart Count: 1
Last recovery: mem_sensor (pid 75155) killed by signal 9 -> restarted as pid 75165
```

![before](screenshots/3b-01-before.png)
![after](screenshots/3b-01-after.png)

### Question 1A

The inode changed from `pipe:[237733]` to `pipe:[235301]`, so this is a new
kernel pipe. The fd number is still 3 only because `close()` freed number 3
and `pipe()` got the lowest free number again.

`sysmond` could not keep reading the old `pipefd[0]`:

- The only writer of the old pipe was the dead `mem_sensor`, and `sysmond`
  closed its own write end long ago. The writer count is 0 forever, so every
  `read()` on it returns EOF.
- An anonymous pipe has no name, so a new process cannot open it again. A child
  can get a pipe end only by inheriting it in `fork()`.

So the watchdog closes the old read end (otherwise it leaks one fd per crash),
creates a new pipe before the `fork()` and gives the new write end to the new
`mem_sensor`.

### Question 1B

fd 4 (`/tmp/sysmon_cpu.fifo`) and fd 5 (`/tmp/sysmon_proc.fifo`) are the same
before and after the recovery. The mem recovery touches only the mem pipe, and
the FIFO read fds are opened once at startup and never closed while sysmond
runs.

---

## Experiment 2: Named FIFO writer re-attachment

```bash
kill -9 <cpu_sensor_pid>
ls -l /proc/<sysmond_pid>/fd
ls -l /proc/<new_cpu_sensor_pid>/fd
```

```
CPU Load:
  pid 75181 | every 2 s | Restart Count: 1
  updated 1 s ago
Last recovery: cpu_sensor (pid 75156) killed by signal 9 -> restarted as pid 75181
```

| Process | fds |
|---------|-----|
| sysmond | `3 -> pipe:[235301]`, `4 -> /tmp/sysmon_cpu.fifo`, `5 -> /tmp/sysmon_proc.fifo` |
| new cpu_sensor | `0`, `1`, `2`, `3 -> /tmp/sysmon_cpu.fifo` |

![recovery](screenshots/3b-02-recovery.png)
![fd tables](screenshots/3b-02-fd.png)

### Question 2A

The FIFO file in `/tmp` is only a meeting point in the file system. The data
and the reader/writer counts are kept by the kernel in the FIFO's pipe buffer.
`cpu_sensor` was the only writer. When it died, the kernel closed its fd and
the writer count dropped to 0. A `read()` on an empty FIFO with no writers
returns 0 (EOF), even though the node still exists. The node tells you where to
connect, not whether someone is connected.

### Question 2B

A FIFO `open(O_WRONLY)` blocks only until there is a reader. `sysmond` never
closed its read fd (fd 4). It opened the FIFO at startup and kept it open
during the crash, so a reader was already there when the new `cpu_sensor`
called `open()`, and the call returned right away. The new sensor does not even
see that there was a crash.

---

## Experiment 3: Cascading crash stress test

Each sensor was killed twice with `kill -9`, about 2 seconds apart (6 crashes).

```
fd count before: 6
fd count after:  6
```

```
  PID  PPID STAT COMMAND
75209  2942 Ss   sysmond
75230 75209 S    mem_sensor
75233 75209 S    cpu_sensor
75236 75209 S    proc_sensor
```

```
Memory:     pid 75230 | every 1 s | Restart Count: 2
CPU Load:   pid 75233 | every 2 s | Restart Count: 2
Processes:  pid 75236 | every 5 s | Restart Count: 2
Last recovery: proc_sensor (pid 75226) killed by signal 9 -> restarted as pid 75236
```

After Ctrl+C:

```
ps -ef | grep bin/          -> no sysmond and no sensors
ls -l /tmp/sysmon_*.fifo    -> No such file or directory
```

![restart count](screenshots/3b-03-dashboard.png)
![no zombies](screenshots/3b-03-ps.png)
![fd count](screenshots/3b-03-fd.png)
![cleanup](screenshots/3b-03-cleanup.png)

Results:

- **Restart Count: 2** for all three sensors.
- **No `Z` processes.** Every crashed child was reaped by `waitpid()` right
  after its EOF, before it was replaced.
- **Constant fd count (6):** 0, 1, 2, the mem pipe and the two FIFOs. Every old
  pipe read end was closed before the new pipe was created.
- **Clean shutdown:** Ctrl+C did not cause any extra restart. All sensors were
  reaped and both FIFOs were removed.
