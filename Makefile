# Компилятор и флаги. c2x это будущий C23, gcc его понимает.
# _POSIX_C_SOURCE открывает fork, execvp, waitpid, tcsetpgrp и прочее.
CC = gcc
CFLAGS = -std=c2x -Wall -Wextra -D_POSIX_C_SOURCE=200809L

# Флаги для отладочной сборки: отладочная информация и санитайзеры.
# Санитайзеры ловят утечки памяти и неопределённое поведение.
DBGFLAGS = $(CFLAGS) -g -fsanitize=address,undefined

# Список исходников и объектных файлов, объектные получаются заменой .c на .o.
SRCS = src/main.c src/lexer.c src/parser.c src/exec.c src/jobs.c src/signals.c src/builtins.c
OBJS = $(SRCS:.c=.o)
TARGET = mysh

# Цель по умолчанию, просто собирает бинарник.
all: $(TARGET)

# Линковка: собираем все .o в один бинарник.
# $@ это цель, $^ это все зависимости.
$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

# Правило для одного .o из .c. $< это первый зависимый файл,
# то есть исходник, $@ это цель, то есть объектный файл.
%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Отладочная сборка. Сначала чистим, потом пересобираем с DBGFLAGS.
# Передаём CFLAGS через переменную, чтобы правило %.o подхватило санитайзеры.
debug:
	$(MAKE) clean
	$(MAKE) CFLAGS="$(DBGFLAGS)" $(TARGET)

# Удаляем объектные файлы и бинарник.
clean:
	rm -f $(OBJS) $(TARGET)

# Эти цели не создают файлов с такими именами,
# поэтому объявляем их phony, чтобы make не путался.
.PHONY: all debug clean