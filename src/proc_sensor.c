#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <signal.h>
#include <unistd.h>

static volatile sig_atomic_t stop = 0;

static void handle_term(int sig)
{
    (void)sig;
    stop = 1;
}

/* every process has a directory in /proc named by its PID */
static int is_number(const char *name)
{
    if (name[0] == '\0') {
        return 0;
    }

    for (int i = 0; name[i] != '\0'; i++) {
        if (!isdigit((unsigned char)name[i])) {
            return 0;
        }
    }

    return 1;
}

static int count_processes(void)
{
    DIR *dir = opendir("/proc");
    if (dir == NULL) {
        perror("proc_sensor: opendir /proc");
        return -1;
    }

    int count = 0;
    struct dirent *entry;

    while ((entry = readdir(dir)) != NULL) {
        if (is_number(entry->d_name)) {
            count++;
        }
    }

    closedir(dir);
    return count;
}

int main(void)
{
    /* no SA_RESTART - SIGTERM also breaks a blocked mq_send() or sleep() */
    struct sigaction sa = {0};
    sa.sa_handler = handle_term;
    sigaction(SIGTERM, &sa, NULL);

    mqd_t mq = mq_open(PROC_QUEUE_NAME, O_WRONLY);
    if (mq == (mqd_t)-1) {
        perror("proc_sensor: mq_open");
        return 1;
    }

    ProcData data;

    while (!stop) {
        data.total_procs = count_processes();

        if (data.total_procs != -1) {
            if (mq_send(mq, (const char *)&data, sizeof(data), 1) == -1 &&
                errno != EINTR) {
                perror("proc_sensor: mq_send");
                break;
            }
        }
        sleep(1);
    }

    mq_close(mq);
    return 0;
}
