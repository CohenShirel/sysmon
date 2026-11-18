
#define _POSIX_C_SOURCE 200809L

#include <sysmon.h>

#include <stdio.h>

void *alert_thread(void *arg)
{
    SystemState *state = arg;

    pthread_mutex_lock(&state->lock);

    while (state->running) {
        while (state->running && !state->alert_pending) {
            pthread_cond_wait(&state->alert_cond,
                              &state->lock);
        }

        if (!state->running) {
            break;
        }

        double current_load = state->load1;
        state->alert_pending = false;

        pthread_mutex_unlock(&state->lock);

        fprintf(stderr,
                "\n[ALERT] High system load: %.2f\n",
                current_load);

        pthread_mutex_lock(&state->lock);
    }

    pthread_mutex_unlock(&state->lock);

    return NULL;
}
