CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -O2 -Iinclude -pthread -D_XOPEN_SOURCE=700

# Sources
SRCS = \
	src/main.c \
	src/util.c \
	src/config.c \
	src/pack.c \
	src/manifest.c \
	src/summary.c

# Output layout
BUILD_DIR := build
LIN_DIR := $(BUILD_DIR)/lin
WIN_DIR := $(BUILD_DIR)/win

# Targets
TARGET := $(BUILD_DIR)/cpacker
OBJS := $(patsubst src/%.c,$(LIN_DIR)/%.o,$(SRCS))

# Windows cross-compile (mingw-w64)
# Set MINGW_PREFIX to i686-w64-mingw32 for 32-bit if needed
MINGW_PREFIX ?= x86_64-w64-mingw32
WIN_CC = $(MINGW_PREFIX)-gcc
WIN_CFLAGS = -std=c11 -Wall -Wextra -O2 -Iinclude -DWIN32
WIN_LDFLAGS = -lkernel32
TARGET_WIN := $(BUILD_DIR)/cpacker.exe
OBJS_WIN := $(patsubst src/%.c,$(WIN_DIR)/%.o,$(SRCS))

.PHONY: all clean run windows linux

all: $(TARGET)

linux: $(TARGET)

$(TARGET): $(OBJS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

$(LIN_DIR)/%.o: src/%.c | $(LIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(LIN_DIR):
	mkdir -p $(LIN_DIR)

run: $(TARGET)
	./$(TARGET)

# Windows targets
windows: $(TARGET_WIN)

$(TARGET_WIN): $(OBJS_WIN) | $(BUILD_DIR)
	$(WIN_CC) $(WIN_CFLAGS) $(WIN_LDFLAGS) -o $@ $(OBJS_WIN)

$(WIN_DIR)/%.o: src/%.c | $(WIN_DIR)
	$(WIN_CC) $(WIN_CFLAGS) -c -o $@ $<

$(WIN_DIR):
	mkdir -p $(WIN_DIR)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)
