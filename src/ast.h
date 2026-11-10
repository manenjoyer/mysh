#ifndef AST_H
#define AST_H

#include "common.h"

typedef enum {
    REDIR_INPUT,      /* < */
    REDIR_OUTPUT,     /* > */
    REDIR_APPEND      /* >> */
} RedirType;

typedef struct Redirection {
    RedirType type;
    char *filename;
    struct Redirection *next;
} Redirection;

typedef enum {
    NODE_SIMPLE,
    NODE_SUBSHELL,
    NODE_PIPELINE,
    NODE_AND_OR,
    NODE_LIST
} NodeType;

typedef struct AstNode AstNode;

typedef struct {
    char **argv;
    int argc;
    Redirection *redirs;
} SimpleCmdNode;

typedef struct {
    AstNode *subshell_list;
    Redirection *redirs;
} SubshellNode;

typedef struct {
    AstNode **commands;
    int count;
} PipelineNode;

typedef enum {
    AND_OR_AND,  /* && */
    AND_OR_OR    /* || */
} AndOrType;

typedef struct {
    AstNode *left;
    AndOrType type;
    AstNode *right;
} AndOrNode;

typedef struct {
    AstNode *node;
    bool background;  /* true if '&', false if ';' or '\n' */
} ListItem;

typedef struct {
    ListItem *items;
    int count;
} ListNode;

struct AstNode {
    NodeType type;
    union {
        SimpleCmdNode simple;
        SubshellNode subshell;
        PipelineNode pipeline;
        AndOrNode and_or;
        ListNode list;
    };
};

/* Constructors */
AstNode *ast_create_simple(char **argv, int argc, Redirection *redirs);
AstNode *ast_create_subshell(AstNode *subshell_list, Redirection *redirs);
AstNode *ast_create_pipeline(AstNode **commands, int count);
AstNode *ast_create_and_or(AstNode *left, AndOrType type, AstNode *right);
AstNode *ast_create_list(ListItem *items, int count);

Redirection *redirection_create(RedirType type, const char *filename);
void redirection_free(Redirection *redir);

void ast_free(AstNode *node);
void ast_dump(const AstNode *node);
char *ast_node_label(const AstNode *node);

#endif /* AST_H */
