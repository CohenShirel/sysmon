
#define _POSIX_C_SOURCE 200809L

#include <sysmon.h>

#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <time.h>

#define WORKER_COUNT 4

typedef struct {
    long mem_total;
    long mem_free;
    long mem_avail;
    long swap_total;
    long swap_free;

    double load1;
    double load5;
    double load15;

    int total_procs;

    bool memory_ready;
    bool cpu_ready;
    bool processes_ready;
} ReportSnapshot;

int monitor_is_running(SystemState *state)
{
    int running;

    pthread_mutex_lock(&state->lock);
    running = state->running;
    pthread_mutex_unlock(&state->lock);

    return running;
}

static void take_snapshot(SystemState *state,
                          ReportSnapshot *snapshot)
{
    pthread_mutex_lock(&state->lock);

    snapshot->mem_total = state->mem_total;
    snapshot->mem_free = state->mem_free;
    snapshot->mem_avail = state->mem_avail;
    snapshot->swap_total = state->swap_total;
    snapshot->swap_free = state->swap_free;

    snapshot->load1 = state->load1;
    snapshot->load5 = state->load5;
    snapshot->load15 = state->load15;

    snapshot->total_procs = state->total_procs;

    snapshot->memory_ready = state->memory_ready;
    snapshot->cpu_ready = state->cpu_ready;
    snapshot->processes_ready = state->processes_ready;

    pthread_mutex_unlock(&state->lock);
}

static void print_system_report(SystemState *state)
{
    ReportSnapshot snapshot = {0};
    take_snapshot(state, &snapshot);

    printf("\033[2J\033[H");
    printf("========== SYSTEM STATUS ==========\n");

    printf("\nMemory:\n");

    if (snapshot.memory_ready) {
        printf("MemTotal: %ld kB\n", snapshot.mem_total);
        printf("MemFree: %ld kB\n", snapshot.mem_free);
        printf("MemAvailable: %ld kB\n", snapshot.mem_avail);
        printf("SwapTotal: %ld kB\n", snapshot.swap_total);
        printf("SwapFree: %ld kB\n", snapshot.swap_free);
    } else {
        printf("Memory data unavailable\n");
    }

    printf("\nCPU Load:\n");

    if (snapshot.cpu_ready) {
        printf("Load1: %.2f\n", snapshot.load1);
        printf("Load5: %.2f\n", snapshot.load5);
        printf("Load15: %.2f\n", snapshot.load15);
    } else {
        printf("CPU data unavailable\n");
    }

    printf("\nProcesses:\n");

    if (snapshot.processes_ready) {
        printf("Processes: %d\n", snapshot.total_procs);
    } else {
        printf("Process data unavailable\n");
    }

    printf("\n===================================\n");
    fflush(stdout);
}

int main(void)
{
    SystemState state = {0};
    state.running = true;

    int result = pthread_mutex_init(&state.lock, NULL);
    if (result != 0) {
        fprintf(stderr, "Mutex initialization failed: %s\n",
                strerror(result));
        return 1;
    }

    result = pthread_cond_init(&state.alert_cond, NULL);
    if (result != 0) {
        fprintf(stderr, "Condition initialization failed: %s\n",
                strerror(result));
        pthread_mutex_destroy(&state.lock);
        return 1;
    }

    sigset_t stop_signals;
    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGINT);
    sigaddset(&stop_signals, SIGTERM);

    result = pthread_sigmask(SIG_BLOCK, &stop_signals, NULL);
    if (result != 0) {
        fprintf(stderr, "Cannot block signals: %s\n",
                strerror(result));
        pthread_cond_destroy(&state.alert_cond);
        pthread_mutex_destroy(&state.lock);
        return 1;
    }

    pthread_t threads[WORKER_COUNT];

    void *(*thread_functions[WORKER_COUNT])(void *) = {
        mem_sensor_thread,
        cpu_sensor_thread,
        proc_sensor_thread,
        alert_thread
    };

    int threads_created = 0;
    int exit_status = 0;

    for (int i = 0; i < WORKER_COUNT; i++) {
        result = pthread_create(&threads[i], NULL,
                                thread_functions[i], &state);

        if (result != 0) {
            fprintf(stderr, "Cannot create thread: %s\n",
                    strerror(result));
            exit_status = 1;
            break;
        }

        threads_created++;
    }

    if (threads_created == WORKER_COUNT) {
        while (1) {
            print_system_report(&state);

            struct timespec wait_time = {
                .tv_sec = REPORT_INTERVAL,
                .tv_nsec = 0
            };

            int received_signal = sigtimedwait(
                &stop_signals, NULL, &wait_time);

            if (received_signal == SIGINT ||
                received_signal == SIGTERM) {
                break;
            }

            if (received_signal == -1 &&
                errno != EAGAIN &&
                errno != EINTR) {
                perror("Failed while waiting for signal");
                exit_status = 1;
                break;
            }
        }
    }

    pthread_mutex_lock(&state.lock);
    state.running = false;
    pthread_cond_broadcast(&state.alert_cond);
    pthread_mutex_unlock(&state.lock);

    for (int i = 0; i < threads_created; i++) {
        result = pthread_join(threads[i], NULL);

        if (result != 0) {
            fprintf(stderr, "Cannot join thread: %s\n",
                    strerror(result));
            exit_status = 1;
        }
    }

    pthread_cond_destroy(&state.alert_cond);
    pthread_mutex_destroy(&state.lock);

    printf("\nSystem monitor stopped\n");

    return exit_status;
}
