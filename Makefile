# Shortcuts for the PlatformIO CLI.  Usage: make [build|upload|clean|monitor|fullclean|test-host]
PIO ?= $(shell command -v pio 2>/dev/null || echo $(HOME)/.platformio/penv/bin/pio)
ENV ?= f429zi

.PHONY: all build upload clean fullclean monitor check-pio test-host

all: build

check-pio:
	@command -v $(PIO) >/dev/null 2>&1 || { \
	  echo "error: PlatformIO CLI not found ($(PIO))."; \
	  echo "Install it with:  ~/.platformio/penv/bin/pip install platformio"; \
	  echo "or:               pip install platformio"; \
	  echo "or pass a path:   make PIO=/path/to/pio"; \
	  exit 1; }

build: check-pio
	$(PIO) run -e $(ENV)

upload: check-pio
	$(PIO) run -e $(ENV) -t upload

clean: check-pio
	$(PIO) run -e $(ENV) -t clean

fullclean: check-pio
	$(PIO) run -t fullclean

monitor: check-pio
	$(PIO) device monitor -e $(ENV)

# Host unit test of the ground frame code (runs on the PC, gcc required)
HOST_TEST_BIN := .pio/host/tc_frame_test
test-host:
	@mkdir -p .pio/host
	gcc -std=c99 -Wall -Wextra -Werror -Iinclude -Iinclude/obc -Iinclude/tctm \
	    -I../tusat-fsw/libs/common/include \
	    test/host/tc_frame_test.c src/tctm/tc_frame.c ../tusat-fsw/libs/common/src/crc16.c \
	    -o $(HOST_TEST_BIN)
	./$(HOST_TEST_BIN)
