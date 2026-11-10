#include "ast.h"

Redirection *redirection_create(RedirType type, const char *filename) {
    Redirection *r = safe_malloc(sizeof(Redirection));
    r->type = type;
    r->filename = safe_strdup(filename);
    r->next = NULL;
    return r;
}

void redirection_free(Redirection *redir) {
    while (redir) {
        Redirection *next = redir->next;
        if (redir->filename) {
            free(redir->filename);
        }
        free(redir);
        redir = next;
    }
}

AstNode *ast_create_simple(char **argv, int argc, Redirection *redirs) {
    AstNode *n = safe_malloc(sizeof(AstNode));
    n->type = NODE_SIMPLE;
    n->simple.argv = argv;
    n->simple.argc = argc;
    n->simple.redirs = redirs;
    return n;
}

AstNode *ast_create_subshell(AstNode *subshell_list, Redirection *redirs) {
    AstNode *n = safe_malloc(sizeof(AstNode));
    n->type = NODE_SUBSHELL;
    n->subshell.subshell_list = subshell_list;
    n->subshell.redirs = redirs;
    return n;
}

AstNode *ast_create_pipeline(AstNode **commands, int count) {
    AstNode *n = safe_malloc(sizeof(AstNode));
    n->type = NODE_PIPELINE;
    n->pipeline.commands = commands;
    n->pipeline.count = count;
    return n;
}

AstNode *ast_create_and_or(AstNode *left, AndOrType type, AstNode *right) {
    AstNode *n = safe_malloc(sizeof(AstNode));
    n->type = NODE_AND_OR;
    n->and_or.left = left;
    n->and_or.type = type;
    n->and_or.right = right;
    return n;
}

AstNode *ast_create_list(ListItem *items, int count) {
    AstNode *n = safe_malloc(sizeof(AstNode));
    n->type = NODE_LIST;
    n->list.items = items;
    n->list.count = count;
    return n;
}

void ast_free(AstNode *node) {
    if (!node) return;

    switch (node->type) {
        case NODE_SIMPLE:
            if (node->simple.argv) {
                for (int i = 0; i < node->simple.argc; i++) {
                    free(node->simple.argv[i]);
                }
                free(node->simple.argv);
            }
            redirection_free(node->simple.redirs);
            break;

        case NODE_SUBSHELL:
            ast_free(node->subshell.subshell_list);
            redirection_free(node->subshell.redirs);
            break;

        case NODE_PIPELINE:
            if (node->pipeline.commands) {
                for (int i = 0; i < node->pipeline.count; i++) {
                    ast_free(node->pipeline.commands[i]);
                }
                free(node->pipeline.commands);
            }
            break;

        case NODE_AND_OR:
            ast_free(node->and_or.left);
            ast_free(node->and_or.right);
            break;

        case NODE_LIST:
            if (node->list.items) {
                for (int i = 0; i < node->list.count; i++) {
                    ast_free(node->list.items[i].node);
                }
                free(node->list.items);
            }
            break;
    }

    free(node);
}

static void print_indent(int indent) {
    for (int i = 0; i < indent; i++) {
        printf("  ");
    }
}

static void dump_redirections(const Redirection *r, int indent) {
    while (r) {
        print_indent(indent);
        const char *op = "<";
        if (r->type == REDIR_OUTPUT) op = ">";
        else if (r->type == REDIR_APPEND) op = ">>";
        printf("REDIR: %s '%s'\n", op, r->filename ? r->filename : "");
        r = r->next;
    }
}

static void ast_dump_internal(const AstNode *node, int indent) {
    if (!node) {
        print_indent(indent);
        printf("(NULL)\n");
        return;
    }

    switch (node->type) {
        case NODE_SIMPLE:
            print_indent(indent);
            printf("COMMAND (simple):\n");
            print_indent(indent + 1);
            printf("argv: [");
            for (int i = 0; i < node->simple.argc; i++) {
                printf("'%s'%s", node->simple.argv[i], (i + 1 < node->simple.argc) ? ", " : "");
            }
            printf("]\n");
            if (node->simple.redirs) {
                dump_redirections(node->simple.redirs, indent + 1);
            }
            break;

        case NODE_SUBSHELL:
            print_indent(indent);
            printf("SUBSHELL:\n");
            ast_dump_internal(node->subshell.subshell_list, indent + 1);
            if (node->subshell.redirs) {
                dump_redirections(node->subshell.redirs, indent + 1);
            }
            break;

        case NODE_PIPELINE:
            print_indent(indent);
            printf("PIPELINE:\n");
            for (int i = 0; i < node->pipeline.count; i++) {
                ast_dump_internal(node->pipeline.commands[i], indent + 1);
            }
            break;

        case NODE_AND_OR:
            print_indent(indent);
            printf("AND_OR (%s):\n", (node->and_or.type == AND_OR_AND) ? "&&" : "||");
            print_indent(indent + 1);
            printf("left:\n");
            ast_dump_internal(node->and_or.left, indent + 2);
            print_indent(indent + 1);
            printf("right:\n");
            ast_dump_internal(node->and_or.right, indent + 2);
            break;

        case NODE_LIST:
            print_indent(indent);
            printf("LIST:\n");
            for (int i = 0; i < node->list.count; i++) {
                print_indent(indent + 1);
                printf("item %d [%s]:\n", i + 1, node->list.items[i].background ? "background (&)" : "foreground (;)");
                ast_dump_internal(node->list.items[i].node, indent + 2);
            }
            break;
    }
}

void ast_dump(const AstNode *node) {
    ast_dump_internal(node, 0);
}

static void strbuf_append(char **buf, size_t *len, size_t *cap, const char *s) {
    if (!s) return;
    size_t slen = strlen(s);
    if (*len + slen + 1 > *cap) {
        *cap = (*cap + slen + 1) * 2;
        *buf = safe_realloc(*buf, *cap);
    }
    memcpy(*buf + *len, s, slen);
    *len += slen;
    (*buf)[*len] = '\0';
}

static void append_redirs_label(const Redirection *r, char **buf, size_t *len, size_t *cap) {
    while (r) {
        const char *op = " < ";
        if (r->type == REDIR_OUTPUT) op = " > ";
        else if (r->type == REDIR_APPEND) op = " >> ";
        strbuf_append(buf, len, cap, op);
        strbuf_append(buf, len, cap, r->filename ? r->filename : "");
        r = r->next;
    }
}

static void build_label(const AstNode *node, char **buf, size_t *len, size_t *cap) {
    if (!node) return;
    switch (node->type) {
        case NODE_SIMPLE:
            for (int i = 0; i < node->simple.argc; i++) {
                if (i > 0) strbuf_append(buf, len, cap, " ");
                strbuf_append(buf, len, cap, node->simple.argv[i]);
            }
            append_redirs_label(node->simple.redirs, buf, len, cap);
            break;
        case NODE_SUBSHELL:
            strbuf_append(buf, len, cap, "( ");
            build_label(node->subshell.subshell_list, buf, len, cap);
            strbuf_append(buf, len, cap, " )");
            append_redirs_label(node->subshell.redirs, buf, len, cap);
            break;
        case NODE_PIPELINE:
            for (int i = 0; i < node->pipeline.count; i++) {
                if (i > 0) strbuf_append(buf, len, cap, " | ");
                build_label(node->pipeline.commands[i], buf, len, cap);
            }
            break;
        case NODE_AND_OR:
            build_label(node->and_or.left, buf, len, cap);
            strbuf_append(buf, len, cap, node->and_or.type == AND_OR_AND ? " && " : " || ");
            build_label(node->and_or.right, buf, len, cap);
            break;
        case NODE_LIST:
            for (int i = 0; i < node->list.count; i++) {
                if (i > 0) strbuf_append(buf, len, cap, " ");
                build_label(node->list.items[i].node, buf, len, cap);
                if (node->list.items[i].background) {
                    strbuf_append(buf, len, cap, " &");
                } else if (i + 1 < node->list.count) {
                    strbuf_append(buf, len, cap, ";");
                }
            }
            break;
    }
}

char *ast_node_label(const AstNode *node) {
    size_t cap = 64;
    size_t len = 0;
    char *buf = safe_malloc(cap);
    buf[0] = '\0';
    build_label(node, &buf, &len, &cap);
    return buf;
}
