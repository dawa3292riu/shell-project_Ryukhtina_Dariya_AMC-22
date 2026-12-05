#ifndef BUILTINS_H
#define BUILTINS_H

//Проверяет, является ли команда встроенной
int builtin_is(const char *name);

//Выполняет встроенную команду. Возвращает код возврата
int builtin_exec(int argc, char **argv);

#endif