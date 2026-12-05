#ifndef JOBS_H
#define JOBS_H

#include <sys/types.h>

#define MAX_JOBS 64

typedef enum { JOB_RUNNING, JOB_STOPPED, JOB_DONE } JobState;

typedef struct Job {
    int id;
    pid_t pgid;
    JobState state;
    char *cmdline;
    int is_current;   
} Job;

//Инициализация таблицы заданий
void jobs_init(void);

//Добавляет задание, возвращает id
int jobs_add(pid_t pgid, const char *cmdline);

//Обновляет состояние задания (вызывается после waitpid)
void jobs_update(pid_t pid, int status);

//Выводит список заданий (jobs)
void jobs_list(void);

//Получит задание по спецификатору %n, %+, %- 
Job *jobs_get(const char *spec);

//Удалить завершённое задание
void jobs_remove(int id);

//Проверка наличия остановленных заданий (для exit)
int jobs_has_stopped(void);

//Отладочная информация
void jobs_dump(void);

#endif