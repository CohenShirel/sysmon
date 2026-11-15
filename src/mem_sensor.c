#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

#define MEMINFO_PATH "/proc/meminfo"
#define OUTPUT_PATH "/tmp/sysmon/mem.dat"
#define TEMP_PATH "/tmp/sysmon/mem.dat.tmp"
#define LINE_SIZE 256
#define SAMPLE_INTERVAL 5

static volatile sig_atomic_t running = 1;

static void handle_sigint(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static int update_memory_data(void)
{
    FILE *input = fopen(MEMINFO_PATH, "r");
    if (input == NULL) 
    {
        perror("Failed to open meminfo");
        return -1;
    }

    FILE *output = fopen(TEMP_PATH, "w");
    if (output == NULL) 
    {
        perror("Failed to open output file");
        fclose(input);
        return -1;
    }

    char line[LINE_SIZE];
    int count = 0;
    int status = 0;

    while (fgets(line, sizeof(line), input) != NULL) 
    {
        char key[64];
        unsigned long value;

        if (sscanf(line, "%63[^:]: %lu", key, &value) != 2) 
        {
            continue;
        }

        if (strcmp(key, "MemTotal") == 0 ||
            strcmp(key, "MemFree") == 0 ||
            strcmp(key, "MemAvailable") == 0 ||
            strcmp(key, "SwapTotal") == 0 ||
            strcmp(key, "SwapFree") == 0) {

            if (fprintf(output, "%s: %lu kB\n", key, value) < 0) 
            {
                perror("Failed to write memory metrics");
                status = -1;
                break;
            }

            count++;
        }
    }

    if (ferror(input)) 
    {
        perror("Failed to read meminfo");
        status = -1;
    }

    if (count != 5) 
    {
        fprintf(stderr, "Missing memory metrics\n");
        status = -1;
    }

    if (fclose(input) == EOF) 
    {
        perror("Failed to close meminfo");
        status = -1;
    }

    if (fclose(output) == EOF) 
    {
        perror("Failed to close output file");
        status = -1;
    }

    if (status != 0) 
    {
        remove(TEMP_PATH);
        return -1;
    }

    if (rename(TEMP_PATH, OUTPUT_PATH) != 0) 
    {
        perror("Failed to update memory file");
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

    printf("Memory sensor started\n");

    while (running) 
    {
        if (update_memory_data() != 0) 
        {
            return 1;
        }

        printf("Memory data updated\n");

        if (running) 
        {
            sleep(SAMPLE_INTERVAL);
        }
    }

    printf("Memory sensor stopped\n");
    return 0;
}
