CC      ?= gcc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
CFLAGS  += -Icore

CORE_SRC = core/doip.c core/doip_ecu.c core/uds.c

all: build/doip_server

build/doip_server: linux/doip_server.c $(CORE_SRC) $(wildcard core/*.h)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ linux/doip_server.c $(CORE_SRC)

test: build/doip_server
	./tools/run_tests.sh

clean:
	rm -rf build

.PHONY: all test clean
