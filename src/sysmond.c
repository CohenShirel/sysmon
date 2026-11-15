#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>

#define DATA_DIR "/tmp/sysmon"
#define MEM_FILE "/tmp/sysmon/mem.dat"
#define CPU_FILE "/tmp/sysmon/cpu.dat"
#define PROC_FILE "/tmp/sysmon/proc.dat"

#define LINE_SIZE 256
#define REPORT_INTERVAL 5

static volatile sig_atomic_t running = 1;

static void handle_sigint(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static int create_data_directory(void)
{
    if (mkdir(DATA_DIR, 0755) == -1) 
    {
        if (errno != EEXIST) 
        {
            perror("Cannot create data directory");
            return -1;
        }
    }

    struct stat dir_info;

    if (stat(DATA_DIR, &dir_info) == -1) 
    {
        perror("Cannot check data directory");
        return -1;
    }

    if (!S_ISDIR(dir_info.st_mode)) 
    {
        fprintf(stderr, "%s is not a directory\n", DATA_DIR);
        return -1;
    }

    return 0;
}

static int print_file_data(const char *file_path)
{
    FILE *data_file = fopen(file_path, "r");

    if (data_file == NULL) 
    {
        printf("Data not available: %s\n", file_path);
        return -1;
    }

    char line[LINE_SIZE];

    while (fgets(line, sizeof(line), data_file) != NULL) 
    {
        if (fputs(line, stdout) == EOF) 
        {
            perror("Cannot print file data");
            fclose(data_file);
            return -1;
        }
    }

    if (ferror(data_file)) 
    {
        perror("Cannot read data file");
        fclose(data_file);
        return -1;
    }

    if (fclose(data_file) == EOF) 
    {
        perror("Cannot close data file");
        return -1;
    }

    return 0;
}

static void print_system_report(void)
{
    printf("\n========== SYSTEM STATUS ==========\n");

    printf("\nMemory:\n");
    print_file_data(MEM_FILE);

    printf("\nCPU Load:\n");
    print_file_data(CPU_FILE);

    printf("\nProcesses:\n");
    print_file_data(PROC_FILE);

    printf("===================================\n");
}

int main(void)
{
    if (create_data_directory() != 0) 
    {
        return 1;
    }

    struct sigaction action = {0};
    action.sa_handler = handle_sigint;
    sigemptyset(&action.sa_mask);

    if (sigaction(SIGINT, &action, NULL) == -1) 
    {
        perror("Cannot register signal handler");
        return 1;
    }

    printf("System monitor started\n");

    while (running) 
    {
        print_system_report();

        fflush(stdout);

        if (running) 
        {
            sleep(REPORT_INTERVAL);
        }
    }

    printf("System monitor stopped\n");

    return 0;
}
