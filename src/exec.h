#ifndef EXEC_H
#define EXEC_H

#include "common.h"
#include "ast.h"

int exec_node(AstNode *node);
int exec_list(ListNode *list);
char *ast_to_cmd_string(const AstNode *node);

#endif /* EXEC_H */
