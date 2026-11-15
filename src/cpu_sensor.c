#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <signal.h>
#include <unistd.h>

#define LOADAVG_PATH "/proc/loadavg"
#define OUTPUT_PATH "/tmp/sysmon/cpu.dat"
#define TEMP_PATH "/tmp/sysmon/cpu.dat.tmp"
#define SAMPLE_INTERVAL 5

static volatile sig_atomic_t running = 1;

static void handle_sigint(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static int update_cpu_data(void)
{
    FILE *input = fopen(LOADAVG_PATH, "r");
    if (input == NULL) 
    {
        perror("Failed to open loadavg");
        return -1;
    }

    double load1, load5, load15;

    if (fscanf(input, "%lf %lf %lf",
               &load1, &load5, &load15) != 3) 
               {
        fprintf(stderr, "Failed to parse CPU load averages\n");
        fclose(input);
        return -1;
    }

    if (fclose(input) == EOF) 
    {
        perror("Failed to close loadavg");
        return -1;
    }

    FILE *output = fopen(TEMP_PATH, "w");
    if (output == NULL) 
    {
        perror("Failed to open CPU output file");
        return -1;
    }

    int status = 0;

    if (fprintf(output,
                "Load1: %.2f\n"
                "Load5: %.2f\n"
                "Load15: %.2f\n",
                load1, load5, load15) < 0) 
                {
        perror("Failed to write CPU metrics");
        status = -1;
    }

    if (fclose(output) == EOF) 
    {
        perror("Failed to close CPU output file");
        status = -1;
    }

    if (status != 0) 
    {
        remove(TEMP_PATH);
        return -1;
    }

    if (rename(TEMP_PATH, OUTPUT_PATH) != 0) 
    {
        perror("Failed to update CPU file");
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

    printf("CPU sensor started\n");

    while (running) 
    {
        if (update_cpu_data() != 0) 
        {
            return 1;
        }

        printf("CPU data updated\n");

        if (running) 
        {
            sleep(SAMPLE_INTERVAL);
        }
    }

    printf("CPU sensor stopped\n");
    return 0;
}
