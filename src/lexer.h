#ifndef LEXER_H
#define LEXER_H

#include <stddef.h>

/* Типы лексем */
typedef enum {
    TOK_WORD,
    TOK_PIPE,       /*  | */
    TOK_AMP,        /* & */
    TOK_SEMI,       /* ; */
    TOK_AND,        /* && */
    TOK_OR,         /* || */
    TOK_LPAREN,     /* ( */
    TOK_RPAREN,     /* ) */
    TOK_LESS,       /* < */
    TOK_GREAT,      /* > */
    TOK_DGREAT,     /* >> */
    TOK_EOF
} TokenType;

typedef struct Token {
    TokenType type;
    char *text;         /*для TOK_WORD*/
    struct Token *next;
} Token;

/*Разбивает строку на список токенов. Возвращает NULL при ошибке. */
Token *lexer_tokenize(const char *input);

/*Освобождает список токенов */
void lexer_free(Token *tokens);

/*Отладочный вывод токенов */
void lexer_dump(Token *tokens);

#endif