
#define _POSIX_C_SOURCE 200809L

#include <sysmon.h>

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define MEMINFO_PATH "/proc/meminfo"
#define LINE_SIZE 256

typedef struct {
    long mem_total;
    long mem_free;
    long mem_avail;
    long swap_total;
    long swap_free;
} MemorySample;

static int read_memory_metrics(MemorySample *sample)
{
    FILE *input = fopen(MEMINFO_PATH, "r");
    if (input == NULL) {
        perror("Failed to open meminfo");
        return -1;
    }

    char line[LINE_SIZE];
    int fields_found = 0;
    int status = 0;

    while (fgets(line, sizeof(line), input) != NULL) {
        char key[64];
        long value;

        if (sscanf(line, "%63[^:]: %ld", key, &value) != 2) {
            continue;
        }

        if (strcmp(key, "MemTotal") == 0) {
            sample->mem_total = value;
            fields_found++;
        } else if (strcmp(key, "MemFree") == 0) {
            sample->mem_free = value;
            fields_found++;
        } else if (strcmp(key, "MemAvailable") == 0) {
            sample->mem_avail = value;
            fields_found++;
        } else if (strcmp(key, "SwapTotal") == 0) {
            sample->swap_total = value;
            fields_found++;
        } else if (strcmp(key, "SwapFree") == 0) {
            sample->swap_free = value;
            fields_found++;
        }
    }

    if (ferror(input)) {
        perror("Failed to read meminfo");
        status = -1;
    }

    if (fclose(input) == EOF) {
        perror("Failed to close meminfo");
        status = -1;
    }

    if (fields_found != 5) {
        fprintf(stderr, "Missing memory metrics\n");
        status = -1;
    }

    return status;
}

void *mem_sensor_thread(void *arg)
{
    SystemState *state = arg;

    while (monitor_is_running(state)) {
        MemorySample sample = {0};
        int status = read_memory_metrics(&sample);

        pthread_mutex_lock(&state->lock);

        if (status == 0) {
            state->mem_total = sample.mem_total;
            state->mem_free = sample.mem_free;
            state->mem_avail = sample.mem_avail;
            state->swap_total = sample.swap_total;
            state->swap_free = sample.swap_free;
        }

        state->memory_ready = (status == 0);

        pthread_mutex_unlock(&state->lock);

        sleep(SENSOR_INTERVAL);
    }

    return NULL;
}

