

#define _POSIX_C_SOURCE 200809L

#include <sysmon.h>

#include <stdio.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <unistd.h>

#define PROC_PATH "/proc"

static int is_pid_name(const char *name)
{
    if (*name == '\0') {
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
    DIR *dir = opendir(PROC_PATH);
    if (dir == NULL) {
        perror("Failed to open /proc");
        return -1;
    }

    int process_count = 0;
    int status = 0;
    struct dirent *entry;

    while (1) {
        errno = 0;
        entry = readdir(dir);

        if (entry == NULL) {
            if (errno != 0) {
                perror("Failed to read /proc");
                status = -1;
            }
            break;
        }

        if (is_pid_name(entry->d_name)) {
            process_count++;
        }
    }

    if (closedir(dir) == -1) {
        perror("Failed to close /proc");
        status = -1;
    }

    if (status != 0) {
        return -1;
    }

    return process_count;
}

void *proc_sensor_thread(void *arg)
{
    SystemState *state = arg;

    while (monitor_is_running(state)) {
        int process_count = count_processes();

        pthread_mutex_lock(&state->lock);

        if (process_count >= 0) {
            state->total_procs = process_count;
        }

        state->processes_ready = (process_count >= 0);

        pthread_mutex_unlock(&state->lock);

        sleep(SENSOR_INTERVAL);
    }

    return NULL;
}
