#include "builtins.h"
#include "jobs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>


/*Список всех встроенных команд. Нужен, чтобы быстро понять,
своя это команда или надо запускать внешнюю программу*/
static char *builtin_names[] = {
    "cd", "pwd", "echo", "help", "exit", "jobs", "fg", "bg", "kill", "wait", NULL
};

//Проверка: имя команды - это builtin? Просто идём по массиву и сравниваем
int builtin_is(const char *name) {
    for (int i = 0; builtin_names[i]; i++)
        if (strcmp(name, builtin_names[i]) == 0) return 1;
    return 0;
}

/*Главная функция исполнения builtin-ов. Возвращает код возврата, как обычная команда*/
int builtin_exec(int argc, char **argv) {
    if (argc == 0) return 0;

    /*cd: без аргумента идём в HOME из окружения, с аргументом - в указанный каталог.
    getenv возвращает NULL, если HOME не задан, это отдельная ошибка*/
    if (strcmp(argv[0], "cd") == 0) {
        const char *dir = argc > 1 ? argv[1] : getenv("HOME");
        if (!dir) { fprintf(stderr, "mysh: cd: HOME not set\n"); return 1; }
        if (chdir(dir) != 0) { perror("mysh: cd"); return 1; }  /*каталога нет или нет прав*/
        return 0;
    }

    /*pwd: getcwd возвращает текущий каталог. 4096 - с запасом под длинный путь*/
    if (strcmp(argv[0], "pwd") == 0) {
        char buf[4096];
        if (getcwd(buf, sizeof(buf))) printf("%s\n", buf);
        else { perror("mysh: pwd"); return 1; }
        return 0;
    }

    /*echo: поддерживаем единственную опцию -n (без перевода строки).Флаги \n \t внутри аргументов НЕ раскрываются, по ТЗ это не нужно*/
    if (strcmp(argv[0], "echo") == 0) {
        int newline = 1;
        int start = 1;
        if (argc > 1 && strcmp(argv[1], "-n") == 0) {
            newline = 0;
            start = 2;                     /*пропускаем сам -n*/
        }
        for (int i = start; i < argc; i++) {
            if (i > start) putchar(' ');   /*пробел между аргументами, но не перед первым*/
            fputs(argv[i], stdout);
        }
        if (newline) putchar('\n');
        return 0;
    }

    /*help: просто печатает справку. Формат свой*/
    if (strcmp(argv[0], "help") == 0) {
        printf("mysh builtins:\n");
        printf("cd [dir] смена текущего каталога\n");
        printf("pwd вывод текущего каталога\n");
        printf("echo [-n] вывод аргументов\n");
        printf("help краткая справка по встроенным командам\n");
        printf("exit [code] завершение работы интерпретатора\n");
        printf("jobs список заданий\n");
        printf("fg [%%n] перевод задания на передний план\n");
        printf("bg [%%n] продолжение остановленного задания в фоне\n");
        printf("kill отправка сигнала процессу или заданию\n");
        printf("wait [pid|%%n] ожидание завершения заданий\n");
        return 0;
    }

    /*exit: код приводим к 0..255, как требует ТЗ.
    Проверка на остановленные задания - упрощённая: печатаем предупреждение,но всё равно выходим. Полноценную «две попытки» не делала*/
    if (strcmp(argv[0], "exit") == 0) {
        if (jobs_has_stopped()) {
            fprintf(stderr, "mysh: exit: there are stopped jobs\n");
            /*Вторая попытка должна завершить - для простоты сразу выходим*/
        }
        int code = argc > 1 ? atoi(argv[1]) : 0;
        exit(code & 0xFF);
    }

    /*jobs: печать таблицы заданий, вся логика в jobs.c.*/
    if (strcmp(argv[0], "jobs") == 0) {
        jobs_list();
        return 0;
    }

    /*fg: посылаем SIGCONT всей группе задания, потом ждём.
    Упрощение: терминал явно не передаём через tcsetpgrp - для базовой части достаточно, чтобы команда просто продолжила работу*/
    if (strcmp(argv[0], "fg") == 0) {
        const char *spec = argc > 1 ? argv[1] : "%+";   /*по умолчанию текущее задание*/
        Job *j = jobs_get(spec);
        if (!j) { fprintf(stderr, "mysh: fg: no such job\n"); return 1; }
        kill(-j->pgid, SIGCONT);                        /*минус - посылаем всей группе*/
        j->state = JOB_RUNNING;
        int status;
        waitpid(-j->pgid, &status, WUNTRACED);          /*WUNTRACED, чтобы поймать остановку*/
        if (WIFEXITED(status)) return WEXITSTATUS(status);
        if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
        return 0;
    }

    /*bg: просто продолжаем остановленное задание, терминал не забираем.*/
    if (strcmp(argv[0], "bg") == 0) {
        const char *spec = argc > 1 ? argv[1] : "%+";
        Job *j = jobs_get(spec);
        if (!j) { fprintf(stderr, "mysh: bg: no such job\n"); return 1; }
        kill(-j->pgid, SIGCONT);
        j->state = JOB_RUNNING;
        return 0;
    }

    /* kill: упрощённо. Поддерживаем -s СИГНАЛ и -СИГНАЛ.Спецификаторы заданий (%n) пока не разбираем - только числовые PID*/
    if (strcmp(argv[0], "kill") == 0) {
        int sig = SIGTERM;                              /*по умолчанию SIGTERM */
        int start = 1;
        if (argc > 1 && strcmp(argv[1], "-s") == 0 && argc > 2) {
            sig = atoi(argv[2]);                        
            start = 3;
        } else if (argc > 1 && argv[1][0] == '-') {
            sig = atoi(argv[1] + 1);                    
            start = 2;
        }
        for (int i = start; i < argc; i++) {
            pid_t pid = atoi(argv[i]);
            if (pid > 0) kill(pid, sig);
        }
        return 0;
    }

    /*wait: упрощённо ждём всех, но с WNOHANG в цикле, то есть по факту просто «подчищаем» уже завершённых. 
    Полноценное ожидание конкретного задания не реализовывала*/
    if (strcmp(argv[0], "wait") == 0) {
        int status;
        while (waitpid(-1, &status, WNOHANG) > 0) ;
        return 0;
    }

    return 127;   /*сюда не должны попадать, если builtin_is сработал*/
}