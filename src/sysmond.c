#define _POSIX_C_SOURCE 200809L

#include <sysmon_ipc.h>

#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

static pid_t mem_pid = 0;
static pid_t cpu_pid = 0;
static pid_t proc_pid = 0;

static mqd_t mem_q = (mqd_t)-1;
static mqd_t cpu_q = (mqd_t)-1;
static mqd_t proc_q = (mqd_t)-1;

static volatile sig_atomic_t stop = 0;

static void handle_stop(int sig)
{
    (void)sig;
    stop = 1;
}

/* create a new empty queue that holds MAX_MESSAGES messages of msg_size bytes */
static mqd_t create_queue(const char *name, long msg_size)
{
    struct mq_attr attr = {0};
    attr.mq_maxmsg = MAX_MESSAGES;
    attr.mq_msgsize = msg_size;

    mq_unlink(name);    /* remove a queue left from an old run */

    /* O_NONBLOCK so an empty queue doesn't stop the dashboard */
    mqd_t q = mq_open(name, O_CREAT | O_RDONLY | O_NONBLOCK, 0666, &attr);
    if (q == (mqd_t)-1) {
        perror(name);
    }
    return q;
}

static void close_queues(void)
{
    if (mem_q != (mqd_t)-1) mq_close(mem_q);
    if (cpu_q != (mqd_t)-1) mq_close(cpu_q);
    if (proc_q != (mqd_t)-1) mq_close(proc_q);
}

static pid_t start_sensor(char *path)
{
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        char *args[] = { path, NULL };
        char *env[] = { NULL };

        /* the sensor opens its own queue for writing - it doesn't need ours */
        close_queues();

        /* Ctrl+C goes only to sysmond, it stops the sensors with SIGTERM */
        signal(SIGINT, SIG_IGN);

        execve(path, args, env);
        perror("execve");
        _exit(1);
    }

    return pid;
}

/* take all waiting messages and keep the last one (and its priority) */
static void receive_latest(mqd_t q, void *data, size_t size,
                           unsigned *prio, time_t *last_update)
{
    unsigned p;

    /* the buffer is exactly mq_msgsize, as mq_receive requires */
    while (mq_receive(q, (char *)data, size, &p) == (ssize_t)size) {
        *prio = p;
        *last_update = time(NULL);
    }

    if (errno != EAGAIN && errno != EINTR) {
        perror("mq_receive");
    }
}

static void print_age(time_t last_update)
{
    if (last_update == 0) {
        printf("  waiting for data...\n");
    } else {
        printf("  updated %ld s ago\n", (long)(time(NULL) - last_update));
    }
}

static void run_dashboard(void)
{
    MemData mem = {0};
    CpuData cpu = {0};
    ProcData procs = {0};
    unsigned mem_prio = 0, cpu_prio = 0, proc_prio = 0;
    time_t mem_time = 0, cpu_time = 0, proc_time = 0;

    while (!stop) {
        receive_latest(mem_q, &mem, sizeof(mem), &mem_prio, &mem_time);
        receive_latest(cpu_q, &cpu, sizeof(cpu), &cpu_prio, &cpu_time);
        receive_latest(proc_q, &procs, sizeof(procs), &proc_prio, &proc_time);

        printf("\033[2J\033[H");
        printf("========== SYSTEM STATUS (message queues) ==========\n\n");

        printf("Memory (mem_sensor pid %d, priority %u):\n", mem_pid, mem_prio);
        print_age(mem_time);
        printf("  MemTotal:     %ld kB\n", mem.mem_total);
        printf("  MemFree:      %ld kB\n", mem.mem_free);
        printf("  MemAvailable: %ld kB\n", mem.mem_avail);
        printf("  SwapTotal:    %ld kB\n", mem.swap_total);
        printf("  SwapFree:     %ld kB\n\n", mem.swap_free);

        printf("CPU Load (cpu_sensor pid %d, priority %u%s):\n",
               cpu_pid, cpu_prio, (cpu_prio == 10) ? " - HIGH LOAD" : "");
        print_age(cpu_time);
        printf("  %.2f  %.2f  %.2f\n\n", cpu.load1, cpu.load5, cpu.load15);

        printf("Processes (proc_sensor pid %d, priority %u):\n", proc_pid, proc_prio);
        print_age(proc_time);
        printf("  %d\n", procs.total_procs);

        printf("====================================================\n");
        fflush(stdout);

        sleep(1);
    }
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

    close_queues();

    mq_unlink(MEM_QUEUE_NAME);
    mq_unlink(CPU_QUEUE_NAME);
    mq_unlink(PROC_QUEUE_NAME);
}

int main(void)
{
    struct sigaction sa = {0};
    sa.sa_handler = handle_stop;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* the queues must exist before the sensors try to open them */
    mem_q = create_queue(MEM_QUEUE_NAME, sizeof(MemData));
    cpu_q = create_queue(CPU_QUEUE_NAME, sizeof(CpuData));
    proc_q = create_queue(PROC_QUEUE_NAME, sizeof(ProcData));
    if (mem_q == (mqd_t)-1 || cpu_q == (mqd_t)-1 || proc_q == (mqd_t)-1) {
        cleanup();
        return 1;
    }

    mem_pid = start_sensor("./bin/mem_sensor");
    cpu_pid = start_sensor("./bin/cpu_sensor");
    proc_pid = start_sensor("./bin/proc_sensor");
    if (mem_pid == -1 || cpu_pid == -1 || proc_pid == -1) {
        cleanup();
        return 1;
    }

    run_dashboard();

    cleanup();
    printf("\nsysmond stopped\n");
    return 0;
}
