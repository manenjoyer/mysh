#ifndef PARSER_H
#define PARSER_H

#include "lexer.h"
#include "ast.h"

AstNode *parser_parse(TokenStream *stream, char **error_msg);

#endif /* PARSER_H */
