#ifndef AST_H
#define AST_H

/*Типы узлов AST*/
typedef enum {
    NODE_SIMPLE,    //простая команда: word word 
    NODE_PIPELINE,  //pipeline: cmd | cmd
    NODE_AND,   // cmd && cmd 
    NODE_OR,    //cmd || cmd 
    NODE_LIST,  // cmd ; cmd  или  cmd & cmd 
    NODE_SUBSHELL   //( list )
} NodeType;

/* Перенаправление */
typedef struct Redirect {
    int type;           //0 = <, 1 = >, 2 = >> 
    char *file;
    struct Redirect *next; 
} Redirect;

/* Узел AST */
typedef struct AstNode {
    NodeType type;

    /*Для NODE_SIMPLE */
    char **argv;
    int argc;
    Redirect *redirects;

    /*Для составных узлов*/
    struct AstNode *left;
    struct AstNode *right;

    /*Для NODE_LIST: 0 = ';', 1 = '&' */
    int background;
} AstNode;

AstNode *ast_new(NodeType type);
void ast_free(AstNode *node);

#endif