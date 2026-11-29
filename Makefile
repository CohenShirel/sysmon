CC = gcc
CFLAGS = -Wall -Wextra -g -Iinc
LDFLAGS = -lrt

BINS = bin/sysmond bin/mem_sensor bin/cpu_sensor bin/proc_sensor

all: $(BINS)

bin/%: src/%.c inc/sysmon_ipc.h | bin
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

bin:
	mkdir -p bin

clean:
	rm -f $(BINS)

.PHONY: all clean
