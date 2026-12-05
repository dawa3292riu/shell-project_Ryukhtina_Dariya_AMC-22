#include "signals.h"
#include <signal.h>

// Настройка сигналов при старте шелла.
// В интерактивном режиме шелл не должен умирать от Ctrl-C и Ctrl-Z,
// эти сигналы относятся к запущенной команде, а не к самому шеллу.
void signals_init(int interactive) {
    if (interactive) {
        // Игнорируем всё, что прилетает с терминала.
        signal(SIGINT, SIG_IGN);    // Ctrl-C
        signal(SIGQUIT, SIG_IGN);   // Ctrl-'\'
        signal(SIGTSTP, SIG_IGN);   // Ctrl-Z
        signal(SIGTTIN, SIG_IGN);   // фоновое чтение с терминала
        // SIGTTOU особенно важен, иначе tcsetpgrp остановит сам шелл.
        signal(SIGTTOU, SIG_IGN);
    } else {
        // Неинтерактивный режим, ведём себя как обычная программа.
        signal(SIGINT, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
        signal(SIGTSTP, SIG_DFL);
        signal(SIGTTIN, SIG_DFL);
        signal(SIGTTOU, SIG_DFL);
    }
}

// Вызывается в дочернем процессе после fork, но до exec.
// Ребёнок это обычная команда, он должен нормально реагировать на Ctrl-C,
// поэтому возвращаем всем сигналам поведение по умолчанию.
// Иначе ребёнок унаследует наши SIG_IGN и Ctrl-C его не остановит.
void signals_reset_child(void) {
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL);
}