CC = gcc
CFLAGS = -Wall -Wextra -Werror -std=c11 -pedantic -O2
SANFLAGS = -fsanitize=address,undefined -fno-sanitize-recover=all

LIB = libcobs.a
OBJ = src/cobs.o

all: $(LIB)

$(LIB): $(OBJ)
	$(AR) rcs $@ $^

src/cobs.o: src/cobs.c src/cobs.h
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

test: $(LIB) tests/test_cobs tests/test_cobs_asan
	./tests/test_cobs
	./tests/test_cobs_asan

tests/test_cobs: tests/test_cobs.c $(LIB)
	$(CC) $(CFLAGS) -Isrc -o $@ tests/test_cobs.c -L. -lcobs

tests/test_cobs_asan: tests/test_cobs.c src/cobs.c src/cobs.h
	$(CC) $(CFLAGS) $(SANFLAGS) -Isrc -o $@ tests/test_cobs.c src/cobs.c

fuzz: tests/fuzz_cobs
	./tests/fuzz_cobs

tests/fuzz_cobs: tests/fuzz_cobs.c src/cobs.c src/cobs.h
	$(CC) $(CFLAGS) $(SANFLAGS) -Isrc -o $@ tests/fuzz_cobs.c src/cobs.c

clean:
	rm -f $(OBJ) $(LIB) tests/test_cobs tests/test_cobs_asan tests/fuzz_cobs

.PHONY: all test fuzz clean
