#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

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
    int fd = open(PROC_FIFO_PATH, O_WRONLY);
    if (fd == -1) {
        perror("proc_sensor: open fifo");
        return 1;
    }

    ProcData data;

    while (1) {
        data.total_procs = count_processes();

        if (data.total_procs != -1) {
            if (write(fd, &data, sizeof(data)) == -1) {
                perror("proc_sensor: write");
                close(fd);
                return 1;
            }
        }
        sleep(PROC_INTERVAL);
    }
}
