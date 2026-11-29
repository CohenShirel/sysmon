#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t stop = 0;

static void handle_term(int sig)
{
    (void)sig;
    stop = 1;
}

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

int main(void)
{
    /* no SA_RESTART - SIGTERM also breaks a blocked mq_send() or sleep() */
    struct sigaction sa = {0};
    sa.sa_handler = handle_term;
    sigaction(SIGTERM, &sa, NULL);

    mqd_t mq = mq_open(MEM_QUEUE_NAME, O_WRONLY);
    if (mq == (mqd_t)-1) {
        perror("mem_sensor: mq_open");
        return 1;
    }

    MemData data;

    while (!stop) {
        if (read_memory(&data) == 0) {
            if (mq_send(mq, (const char *)&data, sizeof(data), 1) == -1 &&
                errno != EINTR) {
                perror("mem_sensor: mq_send");
                break;
            }
        }
        sleep(1);
    }

    mq_close(mq);
    return 0;
}
