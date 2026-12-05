#ifndef PARSER_H
#define PARSER_H

#include "ast.h"
#include "lexer.h"

/* Разбирает список токенов в AST. Возвращает NULL при синтаксической ошибке. */
AstNode *parse(Token *tokens);

/* Отладочный вывод дерева */
void ast_dump(AstNode *node, int depth);

#endif