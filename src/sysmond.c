#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

static pid_t mem_pid = 0;
static pid_t cpu_pid = 0;
static pid_t proc_pid = 0;

static int mem_fd = -1;
static int cpu_fd = -1;
static int proc_fd = -1;

/* when each sensor sent data last time (0 = nothing yet) */
static time_t mem_time = 0;
static time_t cpu_time = 0;
static time_t proc_time = 0;

static volatile sig_atomic_t stop = 0;

static void handle_stop(int sig)
{
    (void)sig;
    stop = 1;
}

/* fork + execve. the child closes close_fd before exec (-1 = nothing to close) */
static pid_t start_sensor(char *path, char *arg, int close_fd)
{
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        char *args[] = { path, arg, NULL };
        char *env[] = { NULL };

        if (close_fd != -1) {
            close(close_fd);
        }

        execve(path, args, env);
        perror("execve");
        _exit(1);
    }

    return pid;
}

static void set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

/* read everything that arrived and keep only the newest struct */
static void read_sensor(int *fd, void *data, size_t size, const char *name,
                        time_t *last_update)
{
    if (*fd == -1) {
        return;
    }

    ssize_t n;
    while ((n = read(*fd, data, size)) == (ssize_t)size) {
        *last_update = time(NULL);
    }

    /* 0 = EOF, the sensor is gone. EAGAIN = no new data yet */
    if (n == 0) {
        if (!stop) {
            fprintf(stderr, "%s closed its pipe\n", name);
        }
        close(*fd);
        *fd = -1;
    } else if (n == -1 && errno != EAGAIN && errno != EINTR) {
        perror(name);
    }
}

/* returns 1 if there is data to print */
static int print_status(int fd, time_t last_update, int interval)
{
    if (fd == -1) {
        printf("  sensor stopped\n\n");
        return 0;
    }

    if (last_update == 0) {
        printf("  waiting for first data...\n\n");
        return 0;
    }

    printf("  every %d s, updated %ld s ago\n",
           interval, (long)(time(NULL) - last_update));
    return 1;
}

static void print_report(MemData *mem, CpuData *cpu, ProcData *procs)
{
    printf("\033[2J\033[H");
    printf("========== SYSTEM STATUS ==========\n\n");

    printf("Memory (mem_sensor pid %d):\n", mem_pid);
    if (print_status(mem_fd, mem_time, MEM_INTERVAL)) {
        printf("  MemTotal:     %ld kB\n", mem->mem_total);
        printf("  MemFree:      %ld kB\n", mem->mem_free);
        printf("  MemAvailable: %ld kB\n", mem->mem_avail);
        printf("  SwapTotal:    %ld kB\n", mem->swap_total);
        printf("  SwapFree:     %ld kB\n\n", mem->swap_free);
    }

    printf("CPU Load (cpu_sensor pid %d):\n", cpu_pid);
    if (print_status(cpu_fd, cpu_time, CPU_INTERVAL)) {
        printf("  %.2f  %.2f  %.2f\n\n", cpu->load1, cpu->load5, cpu->load15);
    }

    printf("Processes (proc_sensor pid %d):\n", proc_pid);
    if (print_status(proc_fd, proc_time, PROC_INTERVAL)) {
        printf("  %d\n", procs->total_procs);
    }

    printf("===================================\n");
    fflush(stdout);
}

static void cleanup(void)
{
    if (mem_pid > 0) kill(mem_pid, SIGTERM);
    if (cpu_pid > 0) kill(cpu_pid, SIGTERM);
    if (proc_pid > 0) kill(proc_pid, SIGTERM);

    /* waitpid removes the zombies */
    if (mem_pid > 0) waitpid(mem_pid, NULL, 0);
    if (cpu_pid > 0) waitpid(cpu_pid, NULL, 0);
    if (proc_pid > 0) waitpid(proc_pid, NULL, 0);

    if (mem_fd != -1) close(mem_fd);
    if (cpu_fd != -1) close(cpu_fd);
    if (proc_fd != -1) close(proc_fd);

    unlink(CPU_FIFO_PATH);
    unlink(PROC_FIFO_PATH);
}

static void setup_signals(void)
{
    /* no SA_RESTART, so a blocking read() or open() returns on Ctrl+C */
    struct sigaction sa = {0};
    sa.sa_handler = handle_stop;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
}

/* mem_sensor: anonymous pipe, the child gets the write end in argv[1] */
static int start_mem_sensor(void)
{
    int pipefd[2];
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return -1;
    }

    char fd_text[16];
    snprintf(fd_text, sizeof(fd_text), "%d", pipefd[1]);

    mem_pid = start_sensor("./bin/mem_sensor", fd_text, pipefd[0]);
    close(pipefd[1]);       /* only the child writes */
    mem_fd = pipefd[0];

    return (mem_pid == -1) ? -1 : 0;
}

/* cpu_sensor and proc_sensor: named pipes */
static int start_fifo_sensors(void)
{
    if (mkfifo(CPU_FIFO_PATH, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo cpu");
        return -1;
    }
    if (mkfifo(PROC_FIFO_PATH, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo proc");
        return -1;
    }

    /* these children must not inherit the read end of the mem pipe */
    cpu_pid = start_sensor("./bin/cpu_sensor", NULL, mem_fd);
    proc_pid = start_sensor("./bin/proc_sensor", NULL, mem_fd);

    return (cpu_pid == -1 || proc_pid == -1) ? -1 : 0;
}

/* open() on a FIFO blocks until the sensor opens the other side */
static int open_fifos(void)
{
    cpu_fd = open(CPU_FIFO_PATH, O_RDONLY);
    if (cpu_fd == -1) {
        if (!stop) perror("open cpu fifo");
        return -1;
    }

    proc_fd = open(PROC_FIFO_PATH, O_RDONLY);
    if (proc_fd == -1) {
        if (!stop) perror("open proc fifo");
        return -1;
    }

    return 0;
}

/* sensors send every 1, 2 and 5 s - non-blocking reads so the slow one
   doesn't hold the whole dashboard */
static void run_dashboard(void)
{
    MemData mem = {0};
    CpuData cpu = {0};
    ProcData procs = {0};

    set_nonblocking(mem_fd);
    set_nonblocking(cpu_fd);
    set_nonblocking(proc_fd);

    while (!stop) {
        read_sensor(&mem_fd, &mem, sizeof(mem), "mem_sensor", &mem_time);
        read_sensor(&cpu_fd, &cpu, sizeof(cpu), "cpu_sensor", &cpu_time);
        read_sensor(&proc_fd, &procs, sizeof(procs), "proc_sensor", &proc_time);

        if (mem_fd == -1 && cpu_fd == -1 && proc_fd == -1) {
            fprintf(stderr, "all sensors stopped\n");
            return;
        }

        print_report(&mem, &cpu, &procs);
        sleep(1);
    }
}

int main(void)
{
    setup_signals();

    if (start_mem_sensor() == -1 ||
        start_fifo_sensors() == -1 ||
        open_fifos() == -1) {
        cleanup();
        return 1;
    }

    run_dashboard();

    cleanup();
    printf("\nsysmond stopped\n");
    return 0;
}
