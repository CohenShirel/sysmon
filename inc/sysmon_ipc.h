#ifndef SYSMON_IPC_H
#define SYSMON_IPC_H

#define CPU_FIFO_PATH  "/tmp/sysmon_cpu.fifo"
#define PROC_FIFO_PATH "/tmp/sysmon_proc.fifo"

/* every sensor has its own update interval (seconds) */
#define MEM_INTERVAL  1
#define CPU_INTERVAL  2
#define PROC_INTERVAL 5

typedef struct {
    long mem_total;
    long mem_free;
    long mem_avail;
    long swap_total;
    long swap_free;
} MemData;

typedef struct {
    double load1;
    double load5;
    double load15;
} CpuData;

typedef struct {
    int total_procs;
} ProcData;

#endif /* SYSMON_IPC_H */
