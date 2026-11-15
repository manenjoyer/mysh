CC ?= gcc
CPPFLAGS = -D_POSIX_C_SOURCE=200809L
CSTD := $(shell printf '' | $(CC) -std=c23 -x c -E - >/dev/null 2>&1 && echo c23 || echo c2x)
CFLAGS ?= -std=$(CSTD) -Wall -Wextra -Wpedantic -O2
TEST_FLAGS = -std=$(CSTD) -Wall -Wextra -Wpedantic -O2
CLANG := $(shell command -v clang 2>/dev/null || command -v clang-18 2>/dev/null || echo clang)

SRCS = src/common.c \
       src/lexer.c \
       src/ast.c \
       src/parser.c \
       src/redir.c \
       src/signals.c \
       src/jobs.c \
       src/builtin.c \
       src/exec.c \
       src/main.c

HDRS = $(wildcard src/*.h)
TARGET = mysh

.PHONY: all debug clean test test-pty test-repeat check

all: $(TARGET)

$(TARGET): $(SRCS) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SRCS) $(LDFLAGS) -o $@

debug:
	$(MAKE) clean
	$(MAKE) CFLAGS="-std=$(CSTD) -Wall -Wextra -Wpedantic -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer" LDFLAGS="-fsanitize=address,undefined" all

tests/bin:
	mkdir -p $@

tests/bin/test-shell: tests/test_shell.c tests/test_common.c tests/test_common.h | tests/bin
	$(CC) $(CPPFLAGS) $(TEST_FLAGS) tests/test_shell.c tests/test_common.c -o $@

tests/bin/test-pty: tests/test_pty.c tests/test_common.c tests/test_common.h | tests/bin
	$(CC) $(CPPFLAGS) $(TEST_FLAGS) tests/test_pty.c tests/test_common.c -o $@

tests/bin/validate: tests/validate.c tests/test_common.c tests/test_common.h | tests/bin
	$(CC) $(CPPFLAGS) $(TEST_FLAGS) tests/validate.c tests/test_common.c -o $@

test: all tests/bin/test-shell
	./tests/bin/test-shell

test-pty: all tests/bin/test-pty
	./tests/bin/test-pty

test-repeat: all tests/bin/test-pty
	./tests/bin/test-pty 20

check: tests/bin/validate
	./tests/bin/validate $(CLANG)

clean:
	rm -f src/*.o $(TARGET) tests/bin/test-shell tests/bin/test-pty tests/bin/validate
