#include "lexer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Создаём токен и копируем текст, чтобы он не зависел от исходной строки.
static Token *new_token(TokenType type, const char *text) {
    Token *t = malloc(sizeof(Token));
    if (!t) return NULL;
    t->type = type;
    t->text = text ? strdup(text) : NULL;
    t->next = NULL;
    return t;
}

// Пропускаем пробелы и табуляцию. Перевод строки не трогаем,
// он сам по себе является разделителем команд.
static const char *skip_space(const char *p) {
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

// Читаем слово с учётом кавычек и обратной косой черты.
// Возвращаем указатель на символ, где слово закончилось,
// а само слово кладём в out через strdup-подобный буфер.
static const char *read_word(const char *p, char **out) {
    size_t cap = 64, len = 0;
    char *buf = malloc(cap);
    if (!buf) { *out = NULL; return NULL; }

    while (*p) {
        // Вне кавычек любой из этих символов завершает слово.
        if (*p == ' ' || *p == '\t' || *p == '\n' ||
            *p == '|' || *p == '&' || *p == ';' ||
            *p == '(' || *p == ')' || *p == '<' || *p == '>') {
            break;
        }

        if (*p == '\'') {
            // Внутри одинарных кавычек всё буквально, даже обратная косая.
            p++;
            while (*p && *p != '\'') {
                if (len + 1 >= cap) { cap *= 2; buf = realloc(buf, cap); }
                buf[len++] = *p++;
            }
            if (*p != '\'') {
                // Нет закрывающей кавычки, возвращаем NULL как сигнал ошибки.
                free(buf);
                *out = NULL;
                return NULL;
            }
            p++;
        } else if (*p == '"') {
            // Внутри двойных кавычек \ экранирует только ", \ и перевод строки.
            p++;
            while (*p && *p != '"') {
                if (*p == '\\' && (*(p+1) == '"' || *(p+1) == '\\' || *(p+1) == '\n')) {
                    p++;
                }
                if (len + 1 >= cap) { cap *= 2; buf = realloc(buf, cap); }
                buf[len++] = *p++;
            }
            if (*p != '"') {
                free(buf);
                *out = NULL;
                return NULL;
            }
            p++;
        } else if (*p == '\\') {
            // Вне кавычек \ лишает следующий символ специального значения.
            p++;
            if (*p) {
                if (len + 1 >= cap) { cap *= 2; buf = realloc(buf, cap); }
                buf[len++] = *p++;
            }
        } else {
            if (len + 1 >= cap) { cap *= 2; buf = realloc(buf, cap); }
            buf[len++] = *p++;
        }
    }

    buf[len] = '\0';
    *out = buf;
    return p;
}

// Главная функция лексера: превращаем строку в связный список токенов.
Token *lexer_tokenize(const char *input) {
    Token *head = NULL, *tail = NULL;
    const char *p = input;

    while (*p) {
        p = skip_space(p);
        if (*p == '\0') break;

        if (*p == '#') {
            // Комментарий до конца строки, просто пропускаем.
            while (*p && *p != '\n') p++;
            continue;
        }

        Token *tok = NULL;

        // Операторы. Двухсимвольные проверяем раньше односимвольных,
        // иначе && развалится на два &.
        if (*p == '&' && *(p+1) == '&') {
            tok = new_token(TOK_AND, NULL);
            p += 2;
        } else if (*p == '|' && *(p+1) == '|') {
            tok = new_token(TOK_OR, NULL);
            p += 2;
        } else if (*p == '>' && *(p+1) == '>') {
            tok = new_token(TOK_DGREAT, NULL);
            p += 2;
        } else if (*p == '|') {
            tok = new_token(TOK_PIPE, NULL);
            p++;
        } else if (*p == '&') {
            tok = new_token(TOK_AMP, NULL);
            p++;
        } else if (*p == ';') {
            tok = new_token(TOK_SEMI, NULL);
            p++;
        } else if (*p == '(') {
            tok = new_token(TOK_LPAREN, NULL);
            p++;
        } else if (*p == ')') {
            tok = new_token(TOK_RPAREN, NULL);
            p++;
        } else if (*p == '<') {
            tok = new_token(TOK_LESS, NULL);
            p++;
        } else if (*p == '>') {
            tok = new_token(TOK_GREAT, NULL);
            p++;
        } else if (*p == '\n') {
            // Перевод строки работает как точка с запятой.
            tok = new_token(TOK_SEMI, NULL);
            p++;
        } else {
            char *word = NULL;
            const char *next = read_word(p, &word);
            if (!next || !word) {
                // Скорее всего незакрытая кавычка, освобождаем всё и сигналим.
                lexer_free(head);
                return NULL;
            }
            tok = new_token(TOK_WORD, word);
            free(word);
            p = next;
        }

        if (!tok) {
            lexer_free(head);
            return NULL;
        }

        // Добавляем токен в конец списка.
        if (!head) {
            head = tail = tok;
        } else {
            tail->next = tok;
            tail = tok;
        }
    }

    // Последним всегда кладём EOF, парсеру так удобнее.
    Token *eof = new_token(TOK_EOF, NULL);
    if (!head) {
        head = eof;
    } else {
        tail->next = eof;
    }

    return head;
}

// Освобождаем весь список токенов.
void lexer_free(Token *tokens) {
    while (tokens) {
        Token *next = tokens->next;
        free(tokens->text);
        free(tokens);
        tokens = next;
    }
}

// Отладочный вывод токенов для --dump-tokens.
void lexer_dump(Token *tokens) {
    const char *names[] = {
        "WORD", "PIPE", "AMP", "SEMI", "AND", "OR",
        "LPAREN", "RPAREN", "LESS", "GREAT", "DGREAT", "EOF"
    };
    for (Token *t = tokens; t; t = t->next) {
        printf("%s", names[t->type]);
        if (t->text) printf(" \"%s\"", t->text);
        printf("\n");
    }
}