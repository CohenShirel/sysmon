# sysmon - Phase 4 (POSIX message queues)

Same supervisor design as phase 3: `sysmond` starts the three sensors with
`fork()` + `execve()`. The pipe and the FIFOs are replaced by three POSIX
message queues. Every message is one whole struct, and every message has a
priority.

```text
                 sysmond (parent)
   mq_receive(mem)   mq_receive(cpu)   mq_receive(proc)
        ^                 ^                 ^
  /sysmon_mem_mq    /sysmon_cpu_mq    /sysmon_proc_mq
        |                 |                 |
   mem_sensor        cpu_sensor        proc_sensor
```

## How it works

- `sysmond` removes old queues (`mq_unlink`) and creates the three queues with
  `mq_open(O_CREAT | O_RDONLY, 0666, &attr)`, where
  `mq_maxmsg = MAX_MESSAGES` (10) and `mq_msgsize = sizeof(the struct)`.
  This is done **before** the sensors start, so the queues already exist.
- The children close the queue descriptors they got from `sysmond` before
  `execve()`. Each sensor opens its own queue with `O_WRONLY`.
- Every sensor sends one struct every second with `mq_send()`.
  `mem_sensor` and `proc_sensor` use priority 1. `cpu_sensor` uses priority 10
  when `load1 > 1.50`, so high-load messages are received first.
- `sysmond` reads the queues with `O_NONBLOCK`, so an empty queue doesn't stop
  the dashboard. It shows the data, the child PIDs and the message priorities.
- The sensors close their queue (`mq_close`) when they get `SIGTERM`.
- On Ctrl+C / `SIGTERM`: `sysmond` sends `SIGTERM` to the children, waits for
  them with `waitpid()`, closes the queues and removes them with `mq_unlink()`.

## Build and run

```bash
make clean && make       # links with -lrt
./bin/sysmond            # run from the project root
```

## Checks (second terminal)

```bash
ps -ef | grep bin/          # sysmond + 3 children
ls -l /dev/mqueue           # sysmon_mem_mq, sysmon_cpu_mq, sysmon_proc_mq
cat /dev/mqueue/sysmon_*    # QSIZE = bytes waiting in each queue
```

After Ctrl+C, `ps -ef | grep bin/` shows no sensors and `/dev/mqueue` has no
sysmon queues.
