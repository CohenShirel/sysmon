# sysmond Phase 3 - Diagnostics Report

Environment: Oracle Linux VM (x86_64), gcc, branch `phase3`.

---

## Prerequisites check

Clean build with `-Wall -Wextra -Werror` and no leftovers from older runs:

```bash
make clean && make
ps -ef | grep bin/
ls -l /tmp/sysmon_*.fifo
```

- All four binaries compile with zero warnings.
- `ps` shows no `*_sensor` or `sysmond` processes.
- `ls` prints `No such file or directory` - no FIFO nodes are left.

![prerequisites](screenshots/00-prerequisites.png)

---

## Experiment 1: Inherited file descriptors and pipe inode

```bash
ps -ef | grep bin/
ls -l /proc/<sysmond_pid>/fd /proc/<mem_sensor_pid>/fd /proc/<cpu_sensor_pid>/fd
```

![ps tree](screenshots/01-ps.png)
![fd tables](screenshots/01-fd.png)

| Process | fd | Points to |
|---------|----|-----------|
| sysmond | 3 | `pipe:[227246]` (read end) |
| sysmond | 4 | `/tmp/sysmon_cpu.fifo` |
| sysmond | 5 | `/tmp/sysmon_proc.fifo` |
| mem_sensor | 4 | `pipe:[227246]` (write end) |
| cpu_sensor | 3 | `/tmp/sysmon_cpu.fifo` |

### Question 1A

`mem_sensor` was started as `./bin/mem_sensor 4`, so it got fd **4** in `argv[1]`.
In `/proc/<mem_sensor_pid>/fd` the link `4 -> pipe:[227246]` points to the same
inode as `3 -> pipe:[227246]` in `sysmond`.

A pipe has no name in the file system. The kernel gives every pipe an inode in
`pipefs`, and the number in the brackets is that inode. Two descriptors that
show the same inode are two ends of the same kernel object, so both processes
use the same pipe buffer. `sysmond` created the pipe before `fork()`, the child
inherited both ends, and after `execve()` it kept only the write end (fd 4),
because `sysmond` closed the read end in the child before exec.

### Question 1B

`cpu_sensor` has only fds 0, 1, 2 and `3 -> /tmp/sysmon_cpu.fifo`. It has no
`pipe:[227246]`, because the child closes the read end before `execve()` and
`sysmond` closes its own copy of the write end (`pipefd[1]`) right after it
starts `mem_sensor`. So by the time `cpu_sensor` is forked, `sysmond` has no
write end left to pass on.

If `cpu_sensor` still held `pipefd[1]` by mistake and `mem_sensor` were killed
with `kill -9`, the pipe would still have one writer. The kernel gives `read()`
EOF (return value 0) only when the number of open write ends drops to 0. So
`sysmond` would never see EOF - its `read()` on the pipe would block forever,
and it would never find out that `mem_sensor` is dead.

---

## Experiment 2: FIFO open blocking and WCHAN

The `cpu_sensor` launch in `start_fifo_sensors()` was commented out for this
test only:

```c
/* cpu_pid = start_sensor("./bin/cpu_sensor", NULL, mem_fd); */
```

```bash
ps -eo pid,stat,wchan:20,comm | grep -E "sysmond|sensor"
```

```
  PID STAT WCHAN                COMMAND
73582 S    wait_for_partner     sysmond
73584 S    hrtimer_nanosleep    mem_sensor
73585 S    wait_for_partner     proc_sensor
```

![stalled sysmond](screenshots/02-wchan.png)

### Question 2A

`sysmond` is sleeping in the kernel function **`wait_for_partner`** (in
`fs/pipe.c`, called from `fifo_open`). It is blocked on this line in
`open_fifos()` in `src/sysmond.c`:

```c
cpu_fd = open(CPU_FIFO_PATH, O_RDONLY);
```

Opening a FIFO for reading without `O_NONBLOCK` waits until some process opens
it for writing. `cpu_sensor` was never started, so nobody opens the write side
and `open()` never returns. The dashboard is never printed.

### Question 2B

Both processes are in state `S` (interruptible sleep), but for different reasons:

- `mem_sensor` does not depend on any FIFO. Its pipe was created and inherited
  before the FIFOs. It reads `/proc/meminfo`, writes 40 bytes into the pipe and
  then sleeps in `sleep(MEM_INTERVAL)` (1 s) - that is the `hrtimer_nanosleep` in WCHAN. Its
  `write()` does not block, because the pipe buffer still has room even though
  nobody reads.
- `proc_sensor` is also in `wait_for_partner`: it opened
  `/tmp/sysmon_proc.fifo` with `O_WRONLY` and waits for a reader, because
  `sysmond` is stuck on the CPU FIFO and never reaches
  `open(PROC_FIFO_PATH, O_RDONLY)`.

None of them uses CPU while waiting. `S` means the process sleeps until an event
(a timer or the other side of the FIFO) wakes it up.

### Question 2C

```
sizeof(MemData) = 5 * sizeof(long) = 5 * 8 = 40 bytes   (strace shows write(4, ..., 40) = 40)
pipe buffer     = 65536 bytes
65536 / 40      = 1638.4
```

After 1638 writes the buffer holds 65520 bytes and has only 16 bytes free. A
40-byte write is smaller than `PIPE_BUF` (4096), so the kernel writes it
atomically - all 40 bytes or nothing. Write number 1639 cannot fit, so it blocks
in `pipe_write`.

With one write per second, `mem_sensor` can write for about **1638 seconds
(about 27 minutes)** before `write()` blocks.

After the test the line was restored and the project was rebuilt with `make`.

---

## Experiment 3: EOF vs. EPIPE / SIGPIPE

### Part A - writer crash (EOF)

```bash
kill -9 <proc_sensor_pid>
```

`sysmond` keeps running. It prints `proc_sensor closed its pipe` to stderr, and
the dashboard shows `sensor stopped` under Processes. Memory and CPU keep
updating.

![EOF](screenshots/03a-eof.png)

### Part B - supervisor crash (EPIPE / SIGPIPE)

```bash
strace -p <mem_sensor_pid> -e trace=write,signal
kill -9 <sysmond_pid>
ls -l /tmp/sysmon_*.fifo
```

```
write(4, "..."..., 40) = 40
write(4, "..."..., 40) = -1 EPIPE (Broken pipe)
--- SIGPIPE {si_signo=SIGPIPE, si_code=SI_USER, si_pid=73612, si_uid=1000} ---
+++ killed by SIGPIPE +++
```

```
prw-r--r--. 1 student student 0 Nov 29 05:29 /tmp/sysmon_cpu.fifo
prw-r--r--. 1 student student 0 Nov 29 05:29 /tmp/sysmon_proc.fifo
```

![SIGPIPE](screenshots/03b-sigpipe.png)

### Question 3

**Part A:** `read()` on `PROC_FIFO_PATH` returned **0** (EOF). `proc_sensor` was
the only writer of the FIFO. When it was killed, the kernel closed all its
descriptors, the number of writers dropped to 0, and a read on an empty FIFO
with no writers returns 0. `read_sensor()` sees 0, closes the fd, sets it to -1
and stops reading this sensor.

**Part B:** `kill -9` cannot be caught, so `sysmond` died without running
`cleanup()`. The kernel closed its read end of the pipe. Now the pipe has a
writer but no reader. When `mem_sensor` writes on its next 1-second tick, the
kernel sends it **`SIGPIPE`** and `write()` fails with **`EPIPE`**. There is no
point keeping data that nobody can read. The default action of `SIGPIPE` is to
terminate the process, so strace shows `killed by SIGPIPE`. The same happens to
`cpu_sensor` and `proc_sensor` on their FIFOs.

**Why the FIFOs stay and the pipe disappears:** a FIFO is a node in the file
system, created by `mkfifo()`, and it stays until someone calls `unlink()`.
`sysmond` calls `unlink()` only in `cleanup()`, which never ran after SIGKILL.
An anonymous pipe has no name. It lives only in the kernel and exists only while
some process has a descriptor to it. When the last process closed its end, the
kernel freed it.

The leftovers were removed with `pkill -9 -f _sensor` and `rm -f /tmp/sysmon_*.fifo`.

---

## Experiment 4: Zombie process

```bash
kill -TERM <cpu_sensor_pid>
ps -eo pid,ppid,stat,comm | grep -E "sysmond|sensor"
```

```
  PID  PPID STAT COMMAND
73645  2942 S    sysmond
73647 73645 S    mem_sensor
73648 73645 Z    cpu_sensor
73649 73645 S    proc_sensor
```

After Ctrl+C:

```bash
ps -ef | grep bin/          # no sysmond and no sensors
ls -l /tmp/sysmon_*.fifo    # No such file or directory
```

![zombie](screenshots/04-zombie.png)
![cleanup](screenshots/04-cleanup.png)

### Question 4

When a process exits, the kernel frees its memory and closes its file
descriptors, but it keeps a small entry in the process table with the PID and
the exit status. The parent may still want to know how the child ended (exit
code or signal), so the kernel keeps this information until the parent asks for
it. Until then the child is a zombie (`Z`, `<defunct>`).

`sysmond` does not call `waitpid()` in its main loop. It only sees EOF on the
CPU FIFO and shows `sensor stopped`, so `cpu_sensor` stays a zombie while
`sysmond` runs. On Ctrl+C, `cleanup()` sends `SIGTERM` to the children and then
calls `waitpid(cpu_pid, NULL, 0)` for each one. `waitpid()` reads the exit
status and the kernel removes the entry from the process table, so after
shutdown no zombies are left. `cleanup()` also closes the fds and calls
`unlink()` on both FIFOs.
