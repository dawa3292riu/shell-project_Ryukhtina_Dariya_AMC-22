#include "lexer.h"
#include "parser.h"
#include "exec.h"
#include "jobs.h"
#include "signals.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Чтение строки из файла или stdin с динамическим буфером.
// Буфер растёт по мере надобности, поэтому длинная строка не обрежется.
static char *read_line(FILE *fp) {
    size_t cap = 128, len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    int c;
    while ((c = fgetc(fp)) != EOF && c != '\n') {
        if (len + 1 >= cap) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
        buf[len++] = c;
    }
    if (c == EOF && len == 0) { free(buf); return NULL; }
    buf[len] = '\0';
    return buf;
}

int main(int argc, char **argv) {
    // Если stdin это терминал, значит режим интерактивный.
    int interactive = isatty(STDIN_FILENO);
    int dump_tokens = 0, dump_ast = 0;
    const char *cmd_string = NULL;

    // Разбор аргументов командной строки.
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            cmd_string = argv[++i];
            interactive = 0;   // с -c приглашение не печатаем
        } else if (strcmp(argv[i], "--dump-tokens") == 0) {
            dump_tokens = 1;
        } else if (strcmp(argv[i], "--dump-ast") == 0) {
            dump_ast = 1;
        }
    }

    jobs_init();
    signals_init(interactive);

    // Режим -c: одна строка, выполняем и выходим.
    if (cmd_string) {
        Token *tokens = lexer_tokenize(cmd_string);
        if (!tokens) {
            fprintf(stderr, "mysh: syntax error: unterminated quote\n");
            return 2;
        }
        if (dump_tokens) { lexer_dump(tokens); lexer_free(tokens); return 0; }
        AstNode *ast = parse(tokens);
        if (!ast) { fprintf(stderr, "mysh: syntax error\n"); lexer_free(tokens); return 2; }
        if (dump_ast) { ast_dump(ast, 0); ast_free(ast); lexer_free(tokens); return 0; }
        int ret = exec_node(ast, 0);
        ast_free(ast);
        lexer_free(tokens);
        return ret;
    }

    // Основной цикл: читаем, разбираем, выполняем.
    char *line = NULL;
    while (1) {
        if (interactive) {
            printf("mysh> ");
            fflush(stdout);   // иначе приглашение может залипнуть в буфере
        }
        line = read_line(stdin);
        if (!line) break;   // EOF или Ctrl-D

        Token *tokens = lexer_tokenize(line);
        free(line);
        if (!tokens) continue;   // незакрытая кавычка, просто идём дальше

        if (dump_tokens) { lexer_dump(tokens); lexer_free(tokens); continue; }

        AstNode *ast = parse(tokens);
        if (!ast) {
            fprintf(stderr, "mysh: syntax error\n");
            lexer_free(tokens);
            continue;   // синтаксическая ошибка не роняет шелл
        }

        if (dump_ast) { ast_dump(ast, 0); ast_free(ast); lexer_free(tokens); continue; }

        exec_node(ast, interactive);
        ast_free(ast);
        lexer_free(tokens);
    }

    if (interactive) printf("\n");
    return 0;
}