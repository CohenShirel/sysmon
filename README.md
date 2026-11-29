# sysmon - Phase 3B (watchdog)

Same four programs as phase 3: `sysmond` starts the sensors with
`fork()` + `execve()` and reads binary structs from a pipe (`mem_sensor`) and
two FIFOs (`cpu_sensor`, `proc_sensor`). In this phase `sysmond` is also a
**watchdog**: when a sensor crashes it is reaped and started again, and the
other sensors keep running.

```text
             sysmond (parent / watchdog)
   reads pipefd[0]   reads cpu.fifo   reads proc.fifo
        ^                 ^                 ^
   anonymous pipe    /tmp/sysmon_cpu.fifo  /tmp/sysmon_proc.fifo
        |                 |                 |
   mem_sensor        cpu_sensor        proc_sensor
```

## How it works

- For every sensor `sysmond` keeps a `Sensor` struct: name, PID, read fd,
  restart count and the time of the last data.
- Intervals: memory every 1 s, CPU every 2 s, processes every 5 s.
- The mem pipe is read in blocking mode - `mem_sensor` writes every second, so
  this read paces the loop. The FIFOs are opened with `O_RDONLY | O_NONBLOCK`,
  so a slow or dead cpu/proc sensor never holds the dashboard.
- **Crash detection:** `read()` returns 0 (EOF) when the writer is gone.
  `sysmond` then calls `waitpid(pid, &status, WNOHANG)`. Only if the child
  really ended (`WIFSIGNALED` / `WIFEXITED`) it is restarted, the restart count
  goes up and the dashboard shows "Last recovery: ...".
- **mem_sensor recovery:** the old pipe has no writer anymore, so `sysmond`
  closes the old read fd, creates a new pipe and passes the new write end to
  the new `mem_sensor`.
- **cpu/proc recovery:** `sysmond` keeps its FIFO read fd open and only starts
  a new sensor. Because a reader is already there, the new sensor's
  `open(O_WRONLY)` does not block.
- **No fd leaks:** every child closes all of `sysmond`'s read fds before
  `execve()`, so a sensor holds only its own write end.
- **Clean shutdown:** the sensors ignore `SIGINT`, so Ctrl+C reaches only
  `sysmond`. It sets `stop`, sends `SIGTERM` to the children, reaps them with
  `waitpid()`, closes the fds and `unlink()`s the FIFOs - no false recoveries.

Only the system calls from phase 3 are used: `fork`, `execve`, `pipe`,
`mkfifo`, `open`, `read`, `write`, `close`, `unlink`, `signal`, `kill`,
`waitpid`.

## Build and run

```bash
make clean && make
./bin/sysmond            # run from the project root - it starts ./bin/*_sensor
```

## Checks (second terminal)

```bash
ps -ef | grep bin/                      # sysmond + 3 children
kill -9 <mem_sensor_pid>                # sysmond restarts it
ls -l /proc/$(pgrep -x sysmond)/fd      # new pipe:[...], same FIFO fds
ps -eo pid,ppid,stat,comm | grep -E "sysmond|sensor"   # no Z processes
```

After Ctrl+C there are no sensors and no FIFO files left.
