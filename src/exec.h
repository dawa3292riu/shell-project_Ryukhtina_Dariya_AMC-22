#ifndef EXEC_H
#define EXEC_H

#include "ast.h"

//Выполняет AST. Возвращает код возврата
int exec_node(AstNode *node, int interactive);

#endif