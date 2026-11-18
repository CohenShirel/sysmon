
#ifndef SYSMON_H
#define SYSMON_H

#include <pthread.h>
#include <stdbool.h>

#define SENSOR_INTERVAL 5
#define REPORT_INTERVAL 2
#define CPU_ALERT_THRESHOLD 1.50

typedef struct {
    long mem_total;
    long mem_free;
    long mem_avail;
    long swap_total;
    long swap_free;

    double load1;
    double load5;
    double load15;

    int total_procs;

    bool memory_ready;
    bool cpu_ready;
    bool processes_ready;

    bool alert_pending;
    bool running;

    pthread_mutex_t lock;
    pthread_cond_t alert_cond;
} SystemState;

int monitor_is_running(SystemState *state);

void *mem_sensor_thread(void *arg);
void *cpu_sensor_thread(void *arg);
void *proc_sensor_thread(void *arg);
void *alert_thread(void *arg);

#endif
