CC ?= cc
CFLAGS ?= -O1 -g -Wall -Wextra -Wno-unused-parameter

all: test_core
	./test_core

test_core: test_core.c ../core/toypad_core.c ../core/toypad_core.h
	$(CC) $(CFLAGS) -o $@ test_core.c ../core/toypad_core.c

clean:
	rm -f test_core
