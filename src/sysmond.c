
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define DATA_DIR "/tmp/sysmon"
#define LINE_SIZE 256
#define REPORT_INTERVAL 5
#define SENSOR_COUNT 3

static const char *sensor_paths[SENSOR_COUNT] = {
    "./bin/mem_sensor",
    "./bin/cpu_sensor",
    "./bin/proc_sensor"
};

static const char *sensor_files[SENSOR_COUNT] = {
    "/tmp/sysmon/mem.dat",
    "/tmp/sysmon/cpu.dat",
    "/tmp/sysmon/proc.dat"
};

static const char *sensor_names[SENSOR_COUNT] = {
    "Memory",
    "CPU Load",
    "Processes"
};

static pid_t sensor_pids[SENSOR_COUNT] = {0};

static volatile sig_atomic_t running = 1;
static volatile sig_atomic_t child_exited = 0;

static void handle_stop(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static void handle_sigchld(int signal_number)
{
    (void)signal_number;
    child_exited = 1;
}

static int create_data_directory(void)
{
    if (mkdir(DATA_DIR, 0755) == -1 && errno != EEXIST) {
        perror("Cannot create data directory");
        return -1;
    }

    struct stat dir_info;

    if (stat(DATA_DIR, &dir_info) == -1) {
        perror("Cannot check data directory");
        return -1;
    }

    if (!S_ISDIR(dir_info.st_mode)) {
        fprintf(stderr, "%s is not a directory\n", DATA_DIR);
        return -1;
    }

    return 0;
}

static int register_signals(void)
{
    struct sigaction stop_action = {0};
    stop_action.sa_handler = handle_stop;
    sigemptyset(&stop_action.sa_mask);

    if (sigaction(SIGINT, &stop_action, NULL) == -1 ||
        sigaction(SIGTERM, &stop_action, NULL) == -1) {
        perror("Cannot register stop handler");
        return -1;
    }

    struct sigaction child_action = {0};
    child_action.sa_handler = handle_sigchld;
    child_action.sa_flags = SA_NOCLDSTOP;
    sigemptyset(&child_action.sa_mask);

    if (sigaction(SIGCHLD, &child_action, NULL) == -1) {
        perror("Cannot register SIGCHLD handler");
        return -1;
    }

    return 0;
}

static int start_sensors(void)
{
    for (int i = 0; i < SENSOR_COUNT; i++) {
        if (!running) {
            return -1;
        }

        fflush(stdout);

        pid_t pid = fork();

        if (pid == -1) {
            perror("Cannot create sensor process");
            return -1;
        }

        if (pid == 0) {
            if (freopen("/dev/null", "w", stdout) == NULL) {
                perror("Cannot redirect sensor output");
                _exit(127);
            }

            execl(sensor_paths[i], sensor_paths[i], (char *)NULL);

            perror("Cannot execute sensor");
            _exit(127);
        }

        sensor_pids[i] = pid;

        printf("Started %s (PID: %ld)\n",
               sensor_paths[i], (long)pid);
    }

    return 0;
}

static void collect_finished_children(void)
{
    int status;
    pid_t finished_pid;

    while (1) {
        finished_pid = waitpid(-1, &status, WNOHANG);

        if (finished_pid > 0) {
            for (int i = 0; i < SENSOR_COUNT; i++) {
                if (sensor_pids[i] == finished_pid) {
                    sensor_pids[i] = 0;

                    if (WIFSIGNALED(status)) {
                        fprintf(stderr,
                                "\nALERT: %s sensor stopped by signal %d\n",
                                sensor_names[i],
                                WTERMSIG(status));
                    } else if (WIFEXITED(status)) {
                        fprintf(stderr,
                                "\nALERT: %s sensor exited with code %d\n",
                                sensor_names[i],
                                WEXITSTATUS(status));
                    }

                    break;
                }
            }

            continue;
        }

        if (finished_pid == 0 || errno == ECHILD) {
            break;
        }

        if (errno == EINTR) {
            continue;
        }

        perror("Cannot collect child process");
        break;
    }
}

static int print_file_data(const char *file_path)
{
    FILE *data_file = fopen(file_path, "r");

    if (data_file == NULL) {
        printf("Data not available: %s\n", file_path);
        return -1;
    }

    char line[LINE_SIZE];

    while (fgets(line, sizeof(line), data_file) != NULL) {
        if (fputs(line, stdout) == EOF) {
            perror("Cannot print sensor data");
            fclose(data_file);
            return -1;
        }
    }

    if (ferror(data_file)) {
        perror("Cannot read sensor data");
        fclose(data_file);
        return -1;
    }

    if (fclose(data_file) == EOF) {
        perror("Cannot close sensor data");
        return -1;
    }

    return 0;
}

static void print_system_report(void)
{
    printf("\n========== SYSTEM STATUS ==========\n");

    for (int i = 0; i < SENSOR_COUNT; i++) {
        printf("\n%s:\n", sensor_names[i]);

        if (sensor_pids[i] == 0) {
            printf("Sensor unavailable - process stopped\n");
        } else {
            print_file_data(sensor_files[i]);
        }
    }

    printf("===================================\n");
}

static void stop_sensors(void)
{
    for (int i = 0; i < SENSOR_COUNT; i++) {
        if (sensor_pids[i] > 0) {
            if (kill(sensor_pids[i], SIGINT) == -1 &&
                errno != ESRCH) {
                perror("Cannot stop sensor");
            }
        }
    }

    for (int i = 0; i < SENSOR_COUNT; i++) {
        if (sensor_pids[i] > 0) {
            while (waitpid(sensor_pids[i], NULL, 0) == -1) {
                if (errno == EINTR) {
                    continue;
                }

                if (errno != ECHILD) {
                    perror("Cannot wait for sensor");
                }

                break;
            }

            sensor_pids[i] = 0;
        }
    }
}

int main(void)
{
    if (create_data_directory() != 0) {
        return 1;
    }

    if (register_signals() != 0) {
        return 1;
    }

    if (start_sensors() != 0) {
        stop_sensors();
        return 1;
    }

    printf("System monitor started\n");

    while (running) {
        if (child_exited) {
            child_exited = 0;
            collect_finished_children();
        }

        print_system_report();
        fflush(stdout);

        if (running) {
            sleep(REPORT_INTERVAL);
        }
    }

    stop_sensors();

    printf("System monitor stopped\n");
    return 0;
}
