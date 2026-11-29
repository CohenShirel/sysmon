#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int read_memory(MemData *data)
{
    FILE *input = fopen("/proc/meminfo", "r");
    if (input == NULL) {
        perror("mem_sensor: open /proc/meminfo");
        return -1;
    }

    char line[256];
    char key[64];
    long value;
    int found = 0;

    while (fgets(line, sizeof(line), input) != NULL) {
        if (sscanf(line, "%63[^:]: %ld", key, &value) != 2) {
            continue;
        }

        if (strcmp(key, "MemTotal") == 0) {
            data->mem_total = value;
            found++;
        } else if (strcmp(key, "MemFree") == 0) {
            data->mem_free = value;
            found++;
        } else if (strcmp(key, "MemAvailable") == 0) {
            data->mem_avail = value;
            found++;
        } else if (strcmp(key, "SwapTotal") == 0) {
            data->swap_total = value;
            found++;
        } else if (strcmp(key, "SwapFree") == 0) {
            data->swap_free = value;
            found++;
        }
    }

    fclose(input);
    return (found == 5) ? 0 : -1;
}

int main(int argc, char *argv[])
{
    /* sysmond passes the write end of the pipe as a number in argv[1] */
    int fd = STDOUT_FILENO;
    if (argc > 1) {
        fd = atoi(argv[1]);
    }

    MemData data;

    while (1) {
        if (read_memory(&data) == 0) {
            if (write(fd, &data, sizeof(data)) == -1) {
                perror("mem_sensor: write");
                return 1;
            }
        }
        sleep(MEM_INTERVAL);
    }
}
