#include "parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Текущий токен, который парсер сейчас смотрит.
static Token *cur_tok = NULL;

// Сдвигаемся на следующий токен.
static void advance(void) {
    if (cur_tok) cur_tok = cur_tok->next;
}

// Проверяем тип текущего токена, но не сдвигаемся.
static int match(TokenType type) {
    return cur_tok && cur_tok->type == type;
}

// Проверяем тип и если совпало, сдвигаемся.
static int expect(TokenType type) {
    if (!match(type)) return 0;
    advance();
    return 1;
}

// Прототипы, потому что функции вызывают друг друга по кругу.
static AstNode *parse_list(void);
static AstNode *parse_and_or(void);
static AstNode *parse_pipeline(void);
static AstNode *parse_command(void);
static AstNode *parse_simple(void);

// Разбор цепочки перенаправлений вида < in > out >> log.
// Возвращаем связный список Redirect.
static Redirect *parse_redirects(void) {
    Redirect *head = NULL, *tail = NULL;
    while (match(TOK_LESS) || match(TOK_GREAT) || match(TOK_DGREAT)) {
        int type = 0;
        if (match(TOK_LESS)) type = 0;
        else if (match(TOK_GREAT)) type = 1;
        else type = 2;
        advance();
        if (!match(TOK_WORD)) return NULL;   // после оператора должно быть имя файла
        Redirect *r = calloc(1, sizeof(Redirect));
        r->type = type;
        r->file = strdup(cur_tok->text);
        advance();
        if (!head) head = tail = r;
        else { tail->next = r; tail = r; }
    }
    return head;
}

// Простая команда: имя и аргументы, между ними могут быть перенаправления.
// Перенаправления в начале тоже разрешены, например > out echo hi.
static AstNode *parse_simple(void) {
    Redirect *redirs = parse_redirects();

    if (!match(TOK_WORD)) {
        // Без имени команды это синтаксическая ошибка.
        // Уже собранные перенаправления надо освободить.
        while (redirs) { Redirect *n = redirs->next; free(redirs->file); free(redirs); redirs = n; }
        return NULL;
    }

    AstNode *node = ast_new(NODE_SIMPLE);
    node->redirects = redirs;

    size_t cap = 8;
    node->argv = malloc(cap * sizeof(char*));
    node->argc = 0;

    // Первое слово это имя команды.
    node->argv[node->argc++] = strdup(cur_tok->text);
    advance();

    // Дальше в любом порядке идут аргументы и перенаправления.
    while (match(TOK_WORD) || match(TOK_LESS) || match(TOK_GREAT) || match(TOK_DGREAT)) {
        if (match(TOK_WORD)) {
            if ((size_t)node->argc + 1 >= cap) {
                cap *= 2;
                node->argv = realloc(node->argv, cap * sizeof(char*));
            }
            node->argv[node->argc++] = strdup(cur_tok->text);
            advance();
        } else {
            Redirect *r = parse_redirects();
            if (!r) { ast_free(node); return NULL; }
            if (!node->redirects) {
                node->redirects = r;
            } else {
                Redirect *p = node->redirects;
                while (p->next) p = p->next;
                p->next = r;
            }
        }
    }

    // NULL в конце argv, как требует execvp.
    node->argv[node->argc] = NULL;
    return node;
}

// Команда это либо простая команда, либо подоболочка в скобках.
static AstNode *parse_command(void) {
    if (match(TOK_LPAREN)) {
        advance();
        AstNode *inner = parse_list();
        if (!inner) return NULL;
        if (!expect(TOK_RPAREN)) {
            ast_free(inner);
            return NULL;
        }
        AstNode *node = ast_new(NODE_SUBSHELL);
        node->left = inner;
        node->redirects = parse_redirects();   // ( ... ) > файл
        return node;
    }
    return parse_simple();
}

// Конвейер: команда | команда | команда.
// Строим левоассоциативно: ((a|b)|c).
static AstNode *parse_pipeline(void) {
    AstNode *left = parse_command();
    if (!left) return NULL;

    while (match(TOK_PIPE)) {
        advance();
        AstNode *right = parse_command();
        if (!right) { ast_free(left); return NULL; }
        AstNode *node = ast_new(NODE_PIPELINE);
        node->left = left;
        node->right = right;
        left = node;
    }
    return left;
}

// && и || одинакового приоритета, левоассоциативные.
static AstNode *parse_and_or(void) {
    AstNode *left = parse_pipeline();
    if (!left) return NULL;

    while (match(TOK_AND) || match(TOK_OR)) {
        int is_and = match(TOK_AND);
        advance();
        AstNode *right = parse_pipeline();
        if (!right) { ast_free(left); return NULL; }
        AstNode *node = ast_new(is_and ? NODE_AND : NODE_OR);
        node->left = left;
        node->right = right;
        left = node;
    }
    return left;
}

// Список команд через ; и &.
// & в конце списка тоже разрешён, тогда правая часть пустая.
static AstNode *parse_list(void) {
    AstNode *left = parse_and_or();
    if (!left) return NULL;

    while (match(TOK_SEMI) || match(TOK_AMP)) {
        int bg = match(TOK_AMP);
        advance();
        // Если следующий токен конец строки или ), правая часть не нужна.
        if (match(TOK_EOF) || match(TOK_RPAREN)) {
            if (bg) {
                // & в конце: помечаем левую часть как фоновую.
                AstNode *node = ast_new(NODE_LIST);
                node->left = left;
                node->right = NULL;
                node->background = 1;
                left = node;
            }
            break;
        }
        AstNode *right = parse_and_or();
        if (!right) { ast_free(left); return NULL; }
        AstNode *node = ast_new(NODE_LIST);
        node->left = left;
        node->right = right;
        node->background = bg;
        left = node;
    }
    return left;
}

// Точка входа парсера. Ставим курсор на первый токен и идём с самого верха.
AstNode *parse(Token *tokens) {
    cur_tok = tokens;
    return parse_list();
}

// Отступ для отладочного вывода, чтобы видно было вложенность.
static void indent(int depth) {
    for (int i = 0; i < depth; i++) printf("  ");
}

// Печать дерева для --dump-ast.
void ast_dump(AstNode *node, int depth) {
    if (!node) return;
    indent(depth);
    switch (node->type) {
    case NODE_SIMPLE:
        printf("SIMPLE:");
        for (int i = 0; i < node->argc; i++) printf(" %s", node->argv[i]);
        for (Redirect *r = node->redirects; r; r = r->next)
            printf(" [%s %s]", r->type == 0 ? "<" : (r->type == 1 ? ">" : ">>"), r->file);
        printf("\n");
        break;
    case NODE_PIPELINE: printf("PIPELINE\n"); break;
    case NODE_AND: printf("AND\n"); break;
    case NODE_OR: printf("OR\n"); break;
    case NODE_LIST: printf("LIST (%s)\n", node->background ? "&" : ";"); break;
    case NODE_SUBSHELL: printf("SUBSHELL\n"); break;
    }
    if (node->left) ast_dump(node->left, depth + 1);
    if (node->right) ast_dump(node->right, depth + 1);
}

// Создание пустого узла. calloc сразу обнуляет все поля,
// поэтому left, right, argv, redirects будут NULL, а background нулём.
AstNode *ast_new(NodeType type) {
    AstNode *n = calloc(1, sizeof(AstNode));
    n->type = type;
    return n;
}

// Рекурсивное освобождение дерева. Сначала дети, потом сам узел.
void ast_free(AstNode *node) {
    if (!node) return;
    if (node->argv) {
        for (int i = 0; i < node->argc; i++) free(node->argv[i]);
        free(node->argv);
    }
    Redirect *r = node->redirects;
    while (r) { Redirect *n = r->next; free(r->file); free(r); r = n; }
    ast_free(node->left);
    ast_free(node->right);
    free(node);
}