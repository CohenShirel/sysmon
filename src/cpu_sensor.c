#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <signal.h>
#include <unistd.h>

#define LOAD_LIMIT 1.50
#define NORMAL_PRIO 1
#define ALERT_PRIO 10

static volatile sig_atomic_t stop = 0;

static void handle_term(int sig)
{
    (void)sig;
    stop = 1;
}

static int read_load(CpuData *data)
{
    FILE *input = fopen("/proc/loadavg", "r");
    if (input == NULL) {
        perror("cpu_sensor: open /proc/loadavg");
        return -1;
    }

    int count = fscanf(input, "%lf %lf %lf",
                       &data->load1, &data->load5, &data->load15);
    fclose(input);

    return (count == 3) ? 0 : -1;
}

int main(void)
{
    /* no SA_RESTART - SIGTERM also breaks a blocked mq_send() or sleep() */
    struct sigaction sa = {0};
    sa.sa_handler = handle_term;
    sigaction(SIGTERM, &sa, NULL);

    mqd_t mq = mq_open(CPU_QUEUE_NAME, O_WRONLY);
    if (mq == (mqd_t)-1) {
        perror("cpu_sensor: mq_open");
        return 1;
    }

    CpuData data;

    while (!stop) {
        if (read_load(&data) == 0) {
            /* high load goes first in the queue */
            unsigned prio = (data.load1 > LOAD_LIMIT) ? ALERT_PRIO : NORMAL_PRIO;

            if (mq_send(mq, (const char *)&data, sizeof(data), prio) == -1 &&
                errno != EINTR) {
                perror("cpu_sensor: mq_send");
                break;
            }
        }
        sleep(1);
    }

    mq_close(mq);
    return 0;
}
