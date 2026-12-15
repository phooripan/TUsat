# Shortcuts for the PlatformIO CLI.  Usage: make [build|upload|clean|monitor|fullclean]
PIO ?= $(shell command -v pio 2>/dev/null || echo $(HOME)/.platformio/penv/bin/pio)
ENV ?= f429zi

.PHONY: all build upload clean fullclean monitor check-pio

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
