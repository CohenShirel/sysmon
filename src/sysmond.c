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

typedef struct {
    const char *name;
    char *path;
    pid_t pid;
    int fd;             /* read end: pipe for mem, FIFO for cpu/proc */
    int restarts;
    time_t last_update; /* 0 = no data yet */
} Sensor;

static Sensor mem_sensor = { "mem_sensor", "./bin/mem_sensor", 0, -1, 0, 0 };
static Sensor cpu_sensor = { "cpu_sensor", "./bin/cpu_sensor", 0, -1, 0, 0 };
static Sensor proc_sensor = { "proc_sensor", "./bin/proc_sensor", 0, -1, 0, 0 };

static MemData mem_data;
static CpuData cpu_data;
static ProcData proc_data;

static char last_event[128] = "none";

static volatile sig_atomic_t stop = 0;

static void handle_stop(int sig)
{
    (void)sig;
    stop = 1;
}

static void close_read_fds(void)
{
    if (mem_sensor.fd != -1) close(mem_sensor.fd);
    if (cpu_sensor.fd != -1) close(cpu_sensor.fd);
    if (proc_sensor.fd != -1) close(proc_sensor.fd);
}

/* fork + execve. extra_fd is one more fd the child must close (-1 = none) */
static pid_t start_sensor(char *path, char *arg, int extra_fd)
{
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        char *args[] = { path, arg, NULL };
        char *env[] = { NULL };

        /* the sensor needs only its own write end - don't leak our fds */
        close_read_fds();
        if (extra_fd != -1) {
            close(extra_fd);
        }

        /* Ctrl+C goes only to sysmond, it stops the sensors with SIGTERM.
           SIG_IGN stays after execve */
        signal(SIGINT, SIG_IGN);

        execve(path, args, env);
        perror("execve");
        _exit(1);
    }

    return pid;
}

/* a new pipe every time - the old one has no writer and can't be reused */
static int start_mem_sensor(void)
{
    int pipefd[2];
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return -1;
    }

    char fd_text[16];
    snprintf(fd_text, sizeof(fd_text), "%d", pipefd[1]);

    mem_sensor.pid = start_sensor(mem_sensor.path, fd_text, pipefd[0]);
    close(pipefd[1]);       /* only the child writes */
    mem_sensor.fd = pipefd[0];

    return (mem_sensor.pid == -1) ? -1 : 0;
}

/* sysmond opens the FIFOs first, so the sensor's open(O_WRONLY) never
   blocks and our read fd stays the same across restarts */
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

    cpu_sensor.fd = open(CPU_FIFO_PATH, O_RDONLY | O_NONBLOCK);
    proc_sensor.fd = open(PROC_FIFO_PATH, O_RDONLY | O_NONBLOCK);
    if (cpu_sensor.fd == -1 || proc_sensor.fd == -1) {
        perror("open fifo");
        return -1;
    }

    cpu_sensor.pid = start_sensor(cpu_sensor.path, NULL, -1);
    proc_sensor.pid = start_sensor(proc_sensor.path, NULL, -1);

    return (cpu_sensor.pid == -1 || proc_sensor.pid == -1) ? -1 : 0;
}

/* read() gave 0 = no writer. A new sensor that didn't open the FIFO yet
   also looks like that, so we restart only if waitpid says it ended */
static void check_sensor(Sensor *s)
{
    int status;
    char how[32];

    if (waitpid(s->pid, &status, WNOHANG) != s->pid) {
        return;     /* still running */
    }

    if (WIFSIGNALED(status)) {
        snprintf(how, sizeof(how), "killed by signal %d", WTERMSIG(status));
    } else {
        snprintf(how, sizeof(how), "exited with code %d", WEXITSTATUS(status));
    }

    pid_t old_pid = s->pid;
    s->restarts++;

    if (s == &mem_sensor) {
        close(mem_sensor.fd);
        mem_sensor.fd = -1;
        start_mem_sensor();
    } else {
        s->pid = start_sensor(s->path, NULL, -1);
    }

    snprintf(last_event, sizeof(last_event), "%s (pid %d) %s -> restarted as pid %d",
             s->name, old_pid, how, s->pid);
}

static void read_sensor(Sensor *s, void *data, size_t size)
{
    if (s->fd == -1) {
        return;
    }

    ssize_t n = read(s->fd, data, size);

    if (n == (ssize_t)size) {
        s->last_update = time(NULL);
    } else if (n == 0 && !stop) {
        check_sensor(s);
    } else if (n == -1 && errno != EAGAIN && errno != EINTR) {
        perror(s->name);
    }
}

/* returns 1 if there is data to print */
static int print_status(Sensor *s, int interval)
{
    printf("  pid %d | every %d s | Restart Count: %d\n", s->pid, interval, s->restarts);

    if (s->last_update == 0) {
        printf("  waiting for data...\n\n");
        return 0;
    }

    printf("  updated %ld s ago\n", (long)(time(NULL) - s->last_update));
    return 1;
}

static void print_report(void)
{
    printf("\033[2J\033[H");
    printf("========== SYSTEM STATUS (watchdog) ==========\n\n");

    printf("Memory:\n");
    if (print_status(&mem_sensor, MEM_INTERVAL)) {
        printf("  MemTotal:     %ld kB\n", mem_data.mem_total);
        printf("  MemFree:      %ld kB\n", mem_data.mem_free);
        printf("  MemAvailable: %ld kB\n", mem_data.mem_avail);
        printf("  SwapTotal:    %ld kB\n", mem_data.swap_total);
        printf("  SwapFree:     %ld kB\n\n", mem_data.swap_free);
    }

    printf("CPU Load:\n");
    if (print_status(&cpu_sensor, CPU_INTERVAL)) {
        printf("  %.2f  %.2f  %.2f\n\n", cpu_data.load1, cpu_data.load5, cpu_data.load15);
    }

    printf("Processes:\n");
    if (print_status(&proc_sensor, PROC_INTERVAL)) {
        printf("  %d\n\n", proc_data.total_procs);
    }

    printf("Last recovery: %s\n", last_event);
    printf("==============================================\n");
    fflush(stdout);
}

static void cleanup(void)
{
    if (mem_sensor.pid > 0) kill(mem_sensor.pid, SIGTERM);
    if (cpu_sensor.pid > 0) kill(cpu_sensor.pid, SIGTERM);
    if (proc_sensor.pid > 0) kill(proc_sensor.pid, SIGTERM);

    /* waitpid removes the zombies */
    if (mem_sensor.pid > 0) waitpid(mem_sensor.pid, NULL, 0);
    if (cpu_sensor.pid > 0) waitpid(cpu_sensor.pid, NULL, 0);
    if (proc_sensor.pid > 0) waitpid(proc_sensor.pid, NULL, 0);

    close_read_fds();

    unlink(CPU_FIFO_PATH);
    unlink(PROC_FIFO_PATH);
}

/* the mem pipe is blocking and mem_sensor writes every second, so that
   read paces the loop. the FIFOs are non-blocking, so a slow or dead
   cpu/proc sensor never holds the dashboard */
static void run_dashboard(void)
{
    while (!stop) {
        read_sensor(&mem_sensor, &mem_data, sizeof(mem_data));
        read_sensor(&cpu_sensor, &cpu_data, sizeof(cpu_data));
        read_sensor(&proc_sensor, &proc_data, sizeof(proc_data));

        if (stop) {
            break;
        }

        print_report();

        if (mem_sensor.fd == -1) {
            sleep(1);   /* no pipe to wait on */
        }
    }
}

int main(void)
{
    signal(SIGINT, handle_stop);
    signal(SIGTERM, handle_stop);

    if (start_mem_sensor() == -1 || start_fifo_sensors() == -1) {
        cleanup();
        return 1;
    }

    run_dashboard();

    cleanup();
    printf("\nsysmond stopped\n");
    return 0;
}
