# sysmon - Phase 3

Back to four separate programs, but now `sysmond` is the parent (supervisor).
It starts the three sensors with `fork()` + `execve()` and gets their data
through a pipe and two FIFOs. The data is sent as binary structs
(`MemData`, `CpuData`, `ProcData` in `inc/sysmon_ipc.h`), not as text.

```text
             sysmond (parent)
   reads pipefd[0]   reads cpu.fifo   reads proc.fifo
        ^                 ^                 ^
   anonymous pipe    /tmp/sysmon_cpu.fifo  /tmp/sysmon_proc.fifo
        |                 |                 |
   mem_sensor        cpu_sensor        proc_sensor
```

## How it works

- `sysmond` creates a pipe **before** `fork()`. `mem_sensor` gets the write end
  as a number in `argv[1]` (without an argument it writes to stdout).
  The parent closes the write end, the child closes the read end.
- `sysmond` creates the two FIFOs with `mkfifo()`, starts `cpu_sensor` and
  `proc_sensor`, and opens the FIFOs with `O_RDONLY`.
  Each sensor opens its FIFO with `O_WRONLY`.
- Every sensor sends one struct every second. `sysmond` reads the three structs
  and prints the dashboard.
- If a sensor dies, `read()` returns 0 (EOF) and the dashboard shows
  "sensor stopped".
- On Ctrl+C / `SIGTERM`: `sysmond` sends `SIGTERM` to the children, waits for
  them with `waitpid()`, closes the fds and deletes the FIFOs with `unlink()`.

## Build and run

```bash
make clean && make
./bin/sysmond            # run from the project root - it starts ./bin/*_sensor
```

## Checks (second terminal)

```bash
ps -ef | grep bin/                 # sysmond + 3 children
ls -l /tmp/sysmon_*.fifo           # type 'p' = FIFO
ls -l /proc/$(pgrep -x sysmond)/fd # pipe:[...] and the two FIFOs
```

After Ctrl+C the same commands should show no sensors and no FIFO files.
