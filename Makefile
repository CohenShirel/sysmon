
CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

SRC_DIR = src
BIN_DIR = bin

TARGETS = mem_sensor cpu_sensor proc_sensor sysmond
BINARIES = $(addprefix $(BIN_DIR)/, $(TARGETS))

.PHONY: all clean

all: $(BINARIES)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(BIN_DIR)/%: $(SRC_DIR)/%.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $< -o $@

clean:
	rm -f $(BINARIES)
