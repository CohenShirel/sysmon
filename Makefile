CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -g -Iinc

BINS = bin/sysmond bin/mem_sensor bin/cpu_sensor bin/proc_sensor

all: $(BINS)

bin/%: src/%.c inc/sysmon_ipc.h | bin
	$(CC) $(CFLAGS) $< -o $@

bin:
	mkdir -p bin

clean:
	rm -f $(BINS)

.PHONY: all clean
