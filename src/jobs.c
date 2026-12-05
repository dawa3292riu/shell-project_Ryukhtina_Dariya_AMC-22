#include "jobs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Job job_table[MAX_JOBS];
static int job_count = 0;
static int next_job_id = 1;

// Обнуляем таблицу заданий при старте шелла.
void jobs_init(void) {
    memset(job_table, 0, sizeof(job_table));
    job_count = 0;
    next_job_id = 1;
}

// Добавляем новое задание в первую свободную ячейку.
// Возвращаем номер задания, который увидит пользователь в [1].
int jobs_add(pid_t pgid, const char *cmdline) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_table[i].id == 0) {
            job_table[i].id = next_job_id++;
            job_table[i].pgid = pgid;
            job_table[i].state = JOB_RUNNING;
            job_table[i].cmdline = strdup(cmdline);
            job_table[i].is_current = 0;
            job_count++;
            return job_table[i].id;
        }
    }
    return -1;
}

// Обновление состояния задания по waitpid. Пока заглушка,
// потому что отдельные pid внутри задания не отслеживаем.
void jobs_update(pid_t pid, int status) {
    (void)pid;
    (void)status;
}

// Печать таблицы заданий, формат как в bash: [1]+ Running sleep 10.
void jobs_list(void) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_table[i].id == 0) continue;
        const char *state = "";
        switch (job_table[i].state) {
        case JOB_RUNNING: state = "Running"; break;
        case JOB_STOPPED: state = "Stopped"; break;
        case JOB_DONE: state = "Done"; break;
        }
        char marker = job_table[i].is_current ? '+' : ' ';
        printf("[%d]%c  %-10s %s\n", job_table[i].id, marker, state, job_table[i].cmdline);
    }
}

// Поиск задания по спецификатору: %+ текущее, %n по номеру.
// %- и %имя пока не поддерживаем, это упрощение.
Job *jobs_get(const char *spec) {
    if (!spec) return NULL;
    if (strcmp(spec, "%+") == 0) {
        for (int i = 0; i < MAX_JOBS; i++)
            if (job_table[i].id && job_table[i].is_current) return &job_table[i];
        return NULL;
    }
    if (strcmp(spec, "%-") == 0) {
        // предыдущее задание не отслеживаем
        return NULL;
    }
    if (spec[0] == '%') {
        int id = atoi(spec + 1);
        for (int i = 0; i < MAX_JOBS; i++)
            if (job_table[i].id == id) return &job_table[i];
    }
    return NULL;
}

// Удаляем задание из таблицы и освобождаем строку команды.
// Номер задания после этого может быть переиспользован.
void jobs_remove(int id) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_table[i].id == id) {
            free(job_table[i].cmdline);
            memset(&job_table[i], 0, sizeof(Job));
            job_count--;
            return;
        }
    }
}

// Проверка для exit: есть ли остановленные задания.
// Если есть, exit должен предупредить пользователя.
int jobs_has_stopped(void) {
    for (int i = 0; i < MAX_JOBS; i++)
        if (job_table[i].id && job_table[i].state == JOB_STOPPED) return 1;
    return 0;
}

// Отладочный дамп, чтобы глазами посмотреть, что в таблице.
void jobs_dump(void) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_table[i].id)
            printf("job %d pgid %d state %d\n", job_table[i].id, job_table[i].pgid, job_table[i].state);
    }
}