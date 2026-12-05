#ifndef SIGNALS_H
#define SIGNALS_H

// Инициализирую обработчики сигналов
void signals_init(int interactive);

//Восстановливаю обработчики для дочернего процесса 5
void signals_reset_child(void);

#endif