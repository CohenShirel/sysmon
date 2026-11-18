
#define _POSIX_C_SOURCE 200809L

#include <sysmon.h>

#include <stdio.h>
#include <unistd.h>

#define LOADAVG_PATH "/proc/loadavg"

static int read_cpu_load(double *load1,
                         double *load5,
                         double *load15)
{
    FILE *input = fopen(LOADAVG_PATH, "r");
    if (input == NULL) {
        perror("Failed to open loadavg");
        return -1;
    }

    int values_read = fscanf(input, "%lf %lf %lf",
                             load1, load5, load15);

    if (fclose(input) == EOF) {
        perror("Failed to close loadavg");
        return -1;
    }

    if (values_read != 3) {
        fprintf(stderr, "Failed to read CPU load averages\n");
        return -1;
    }

    return 0;
}

void *cpu_sensor_thread(void *arg)
{
    SystemState *state = arg;

    while (monitor_is_running(state)) {
        double load1, load5, load15;

        int status = read_cpu_load(&load1, &load5, &load15);

        pthread_mutex_lock(&state->lock);

        if (status == 0) {
            state->load1 = load1;
            state->load5 = load5;
            state->load15 = load15;

            if (load1 > CPU_ALERT_THRESHOLD) {
                state->alert_pending = true;
                pthread_cond_signal(&state->alert_cond);
            }
        }

        state->cpu_ready = (status == 0);

        pthread_mutex_unlock(&state->lock);

        sleep(SENSOR_INTERVAL);
    }

    return NULL;
}
