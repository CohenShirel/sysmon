
CC = gcc

CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g -Iinc -pthread
LDFLAGS = -pthread

SRC_DIR = src
BIN_DIR = bin

SOURCES = $(SRC_DIR)/sysmond.c \
          $(SRC_DIR)/mem_sensor.c \
          $(SRC_DIR)/cpu_sensor.c \
          $(SRC_DIR)/proc_sensor.c \
          $(SRC_DIR)/alert.c

TARGET = $(BIN_DIR)/sysmond

.PHONY: all clean

all: $(TARGET)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(TARGET): $(SOURCES) inc/sysmon.h | $(BIN_DIR)
	$(CC) $(CFLAGS) $(SOURCES) -o $@ $(LDFLAGS)

clean:
	rm -f $(BIN_DIR)/sysmond \
	      $(BIN_DIR)/mem_sensor \
	      $(BIN_DIR)/cpu_sensor \
	      $(BIN_DIR)/proc_sensor
