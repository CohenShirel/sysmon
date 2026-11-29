#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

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
    /* open() blocks here until sysmond opens the FIFO for reading */
    int fd = open(CPU_FIFO_PATH, O_WRONLY);
    if (fd == -1) {
        perror("cpu_sensor: open fifo");
        return 1;
    }

    CpuData data;

    while (1) {
        if (read_load(&data) == 0) {
            if (write(fd, &data, sizeof(data)) == -1) {
                perror("cpu_sensor: write");
                close(fd);
                return 1;
            }
        }
        sleep(CPU_INTERVAL);
    }
}
