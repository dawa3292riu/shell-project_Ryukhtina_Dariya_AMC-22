#include "exec.h"
#include "builtins.h"
#include "jobs.h"
#include "signals.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <errno.h>

/*Запоминаем режим*/
static int interactive_mode = 0;

/*Применение перенаправлений.Вызывается уже в дочернем процессе (или в шелле для builtin),чтобы не затронуть дескрипторы самого интерпретатора.
Идём по списку слева направо*/
static int apply_redirects(Redirect *r) {
    for (; r; r = r->next) {
        int fd = -1;
        if (r->type == 0) {
            fd = open(r->file, O_RDONLY);                            /*< файл*/
        } else if (r->type == 1) {
            fd = open(r->file, O_WRONLY | O_CREAT | O_TRUNC, 0666);  /*> файл, обрезаем*/
        } else if (r->type == 2) {
            fd = open(r->file, O_WRONLY | O_CREAT | O_APPEND, 0666); /*>> файл, дописываем*/
        }
        if (fd < 0) {
            perror("mysh: redirect");
            return -1;                                              /*ошибка открытия - отменяем команду*/
        }
        int target = (r->type == 0) ? STDIN_FILENO : STDOUT_FILENO;
        if (dup2(fd, target) < 0) {
            perror("mysh: dup2");
            close(fd);
            return -1;
        }
        close(fd);   /*исходный fd больше не нужен, у нас есть копия в target*/
    }
    return 0;
}

/*Выполнение простой команды: либо builtin, либо внешняя программа*/
static int exec_simple(AstNode *node) {
    if (!node->argv || !node->argv[0]) return 1;

    /*Встроенная команда*/
    if (builtin_is(node->argv[0])) {
        /*Сбрасываем буферы, иначе вывод может попасть не туда после dup2*/
        fflush(stdout);
        fflush(stderr);

        /*Сохраняем текущие stdin/stdout, чтобы потом восстановить.
        Для builtin перенаправления применяются в самом шелле, а не в ребёнке*/
        int saved_in  = dup(STDIN_FILENO);
        int saved_out = dup(STDOUT_FILENO);
        if (saved_in < 0 || saved_out < 0) {
            perror("mysh: dup");
            if (saved_in  >= 0) close(saved_in);
            if (saved_out >= 0) close(saved_out);
            return 1;
        }

        /*Если открыть файл не удалось - восстанавливаем дескрипторы и выходим*/
        if (node->redirects && apply_redirects(node->redirects) < 0) {
            dup2(saved_in,  STDIN_FILENO);
            dup2(saved_out, STDOUT_FILENO);
            close(saved_in);
            close(saved_out);
            return 1;
        }

        /*Выполняем builtin уже с подменёнными дескрипторами*/
        int ret = builtin_exec(node->argc, node->argv);

        /*Сбрасываем буферы и возвращаем дескрипторы как было*/
        fflush(stdout);
        fflush(stderr);
        dup2(saved_in,  STDIN_FILENO);
        dup2(saved_out, STDOUT_FILENO);
        close(saved_in);
        close(saved_out);
        return ret;
    }

    /*Внешняя команда*/
    pid_t pid = fork();
    if (pid < 0) {
        perror("mysh: fork");
        return 1;
    }
    if (pid == 0) {
        /*В ребёнке сигналы должны быть по умолчанию, иначе Ctrl-C его не убьёт*/
        signals_reset_child();

        /*Перенаправления применяем до exec - они касаются только этой команды*/
        if (node->redirects && apply_redirects(node->redirects) < 0) {
            _exit(1);   /*именно _exit, чтобы не выполнять atexit-хендлеры родителя */
        }

        execvp(node->argv[0], node->argv);

        /* Сюда попадаем, только если exec не удался.
        ENOENT - команда не найдена → 127, иначе (нет прав, каталог и т.п.) -> 126. */
        if (errno == ENOENT) _exit(127);
        else _exit(126);
    }

    /*Родитель ждёт ребёнка. Цикл нужен, чтобы пережить EINTR*/
    int status;
    while (waitpid(pid, &status, WUNTRACED) < 0) {
        if (errno != EINTR) {
            perror("mysh: waitpid");
            return 1;
        }
    }

    /*Код возврата: обычное завершение или 128+сигнал*/
    if (WIFEXITED(status))  return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 0;
}

/* Выполнение pipeline.Дерево pipeline левоассоциативное: ((a|b)|c). Поэтому сначала считаем,
    сколько команд, потом собираем их в массив слева направо*/
static int exec_pipeline(AstNode *node) {
    /*Считаем команды: идём по левым ветвям, пока тип NODE_PIPELINE*/
    int ncmds = 0;
    AstNode *cur = node;
    while (cur && cur->type == NODE_PIPELINE) {
        ncmds++;
        cur = cur->left;
    }
    ncmds++;

    /*если это не настоящий pipeline, а один узел - уходим в exec_node*/
    if (ncmds < 2) return exec_node(node->left, interactive_mode);

    /*Массив команд в порядке слева направо*/
    AstNode **cmds = malloc(ncmds * sizeof(AstNode *));
    if (!cmds) return 1;
    cur = node;
    for (int i = ncmds - 1; i >= 0; i--) {
        if (cur->type == NODE_PIPELINE) {
            cmds[i] = cur->right;   /*правая команда - на своё место*/
            cur = cur->left;        /*дальше идём влево*/
        } else {
            cmds[i] = cur;          /*самая левая команда*/
            break;
        }
    }

    int prev_pipe = -1;    /*читающий конец предыдущего канала*/
    pid_t last_pid = 0;

    for (int i = 0; i < ncmds; i++) {
        int pipefd[2] = { -1, -1 };
        /*Канал нужен для всех, кроме последней команды*/
        if (i < ncmds - 1) {
            if (pipe(pipefd) < 0) {
                perror("mysh: pipe");
                free(cmds);
                return 1;
            }
        }

        pid_t pid = fork();
        if (pid < 0) {
            perror("mysh: fork");
            free(cmds);
            return 1;
        }
        if (pid == 0) {
            signals_reset_child();

            /*Вход: подключаемся к читающему концу предыдущего канала*/
            if (prev_pipe != -1) {
                dup2(prev_pipe, STDIN_FILENO);
                close(prev_pipe);
            }

            /*Выход: пишем в следующий канал. Читающий конец закрываем, иначе читатель не получит EOF и конвейер зависнет*/
            if (i < ncmds - 1) {
                close(pipefd[0]);
                dup2(pipefd[1], STDOUT_FILENO);
                close(pipefd[1]);
            }

            /*Перенаправления конкретной команды поверх каналов*/
            AstNode *cmd = cmds[i];
            if (cmd->redirects && apply_redirects(cmd->redirects) < 0) _exit(1);

            /*Builtin в конвейере выполняется в ребёнке, побочные эффекты (например, cd) не влияют на шелл*/
            if (cmd->type == NODE_SIMPLE && builtin_is(cmd->argv[0])) {
                int ret = builtin_exec(cmd->argc, cmd->argv);
                fflush(stdout);
                fflush(stderr);
                _exit(ret);
            }

            execvp(cmd->argv[0], cmd->argv);
            _exit(errno == ENOENT ? 127 : 126);
        }

        /*Родитель: закрываем концы, которые ему не нужны.
        Пишущий конец нового канала и читающий конец старого — в ребёнке, у родителя они только мешают EOF*/
        if (i < ncmds - 1) close(pipefd[1]);
        if (prev_pipe != -1) close(prev_pipe);
        prev_pipe = (i < ncmds - 1) ? pipefd[0] : -1;
        last_pid = pid;
    }

    free(cmds);

    /*Ждём все процессы конвейера. Код возврата берём от последнего (status перезаписывается на каждой итерации)*/
    int status;
    for (int i = 0; i < ncmds; i++) {
        pid_t w;
        do {
            w = waitpid(-1, &status, WUNTRACED);
        } while (w < 0 && errno == EINTR);
    }
    (void)last_pid;

    if (WIFEXITED(status))  return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 0;
}

/*Общая точка входа исполнителя: смотрим тип узла и вызываем нужную функцию*/
int exec_node(AstNode *node, int interactive) {
    if (!node) return 0;
    interactive_mode = interactive;

    switch (node->type) {
    case NODE_SIMPLE:
        return exec_simple(node);

    case NODE_PIPELINE:
        return exec_pipeline(node);

    /*&& : выполняем правую часть, только если левая вернула 0*/
    case NODE_AND: {
        int left = exec_node(node->left, interactive);
        if (left == 0) return exec_node(node->right, interactive);
        return left;
    }

    /*|| : выполняем правую часть, только если левая вернула не 0*/
    case NODE_OR: {
        int left = exec_node(node->left, interactive);
        if (left != 0) return exec_node(node->right, interactive);
        return left;
    }

    /* Список: ; или &.
    Для & - запускаем правую часть в фоне и добавляем задание.
    Упрощение: фоном считается правая часть, левая уже выполнена*/
    case NODE_LIST: {
        int left = exec_node(node->left, interactive);
        if (node->background) {
            pid_t pid = fork();
            if (pid == 0) {
                signals_reset_child();
                _exit(exec_node(node->right, interactive));
            }
            if (pid > 0) {
                int id = jobs_add(pid, "background");
                printf("[%d] %d\n", id, pid);   /*формат [1] 12345*/
                return 0;
            }
            return 1;
        }
        if (node->right) return exec_node(node->right, interactive);
        return left;
    }

    /*Подоболочка: fork, в ребёнке применяем перенаправления и выполняем список.
    Изменения состояния (cd и т.п.) не влияют на родителя*/
    case NODE_SUBSHELL: {
        pid_t pid = fork();
        if (pid < 0) { perror("mysh: fork"); return 1; }
        if (pid == 0) {
            signals_reset_child();
            if (node->redirects && apply_redirects(node->redirects) < 0) _exit(1);
            _exit(exec_node(node->left, interactive));
        }
        int status;
        waitpid(pid, &status, WUNTRACED);
        if (WIFEXITED(status)) return WEXITSTATUS(status);
        if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
        return 0;
    }
    }
    return 0;
}