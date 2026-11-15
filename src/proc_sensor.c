#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>

#define PROC_PATH "/proc"
#define OUTPUT_PATH "/tmp/sysmon/proc.dat"
#define TEMP_PATH "/tmp/sysmon/proc.dat.tmp"
#define SAMPLE_INTERVAL 5

static volatile sig_atomic_t running = 1;

static void handle_sigint(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static int is_pid_name(const char *name)
{
    if (*name == '\0') 
    {
        return 0;
    }

    for (int i = 0; name[i] != '\0'; i++) 
    {
        if (!isdigit((unsigned char)name[i])) 
        {
            return 0;
        }
    }

    return 1;
}

static int count_processes(void)
{
    DIR *dir = opendir(PROC_PATH);
    if (dir == NULL) 
    {
        perror("Failed to open /proc");
        return -1;
    }

    struct dirent *entry;
    int count = 0;
    int status = 0;

    errno = 0;

    while ((entry = readdir(dir)) != NULL) 
    {
        if (is_pid_name(entry->d_name)) 
        {
            count++;
        }

        errno = 0;
    }

    if (errno != 0) 
    {
        perror("Failed to read /proc");
        status = -1;
    }

    if (closedir(dir) == -1) 
    {
        perror("Failed to close /proc");
        status = -1;
    }

    if (status != 0) 
    {
        return -1;
    }

    return count;
}

static int update_process_data(void)
{
    int process_count = count_processes();
    if (process_count < 0) 
    {
        return -1;
    }

    FILE *output = fopen(TEMP_PATH, "w");
    if (output == NULL) 
    {
        perror("Failed to open process output file");
        return -1;
    }

    int status = 0;

    if (fprintf(output, "Processes: %d\n", process_count) < 0) 
    {
        perror("Failed to write process count");
        status = -1;
    }

    if (fclose(output) == EOF) 
    {
        perror("Failed to close process output file");
        status = -1;
    }

    if (status != 0) 
    {
        remove(TEMP_PATH);
        return -1;
    }

    if (rename(TEMP_PATH, OUTPUT_PATH) != 0) 
    {
        perror("Failed to update process file");
        remove(TEMP_PATH);
        return -1;
    }

    return 0;
}

int main(void)
{
    struct sigaction sa = {0};
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGINT, &sa, NULL) == -1) 
    {
        perror("Failed to register signal handler");
        return 1;
    }

    printf("Process sensor started\n");

    while (running) 
    {
        if (update_process_data() != 0) 
        {
            return 1;
        }

        printf("Process data updated\n");

        if (running) 
        {
            sleep(SAMPLE_INTERVAL);
        }
    }

    printf("Process sensor stopped\n");
    return 0;
}
