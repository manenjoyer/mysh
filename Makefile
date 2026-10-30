CC ?= gcc
CFLAGS ?= -std=c2x -Wall -Wextra -D_POSIX_C_SOURCE=200809L
DEBUG_FLAGS = -g -fsanitize=address,undefined

SRCS = src/common.c \
       src/lexer.c \
       src/ast.c \
       src/parser.c \
       src/redir.c \
       src/jobs.c \
       src/signals.c \
       src/builtin.c \
       src/exec.c \
       src/line_edit.c \
       src/main.c

OBJS = $(SRCS:.c=.o)
TARGET = mysh

.PHONY: all debug clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -o $(TARGET)

debug: CFLAGS += $(DEBUG_FLAGS)
debug: clean $(TARGET)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f src/*.o $(TARGET) mysh_debug

test: all
	@chmod +x tests/run_tests.sh
	@./tests/run_tests.sh
