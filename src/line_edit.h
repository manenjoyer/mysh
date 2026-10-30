#ifndef LINE_EDIT_H
#define LINE_EDIT_H

#include "common.h"

void line_edit_init(void);
void line_edit_cleanup(void);

/*
 * Reads a line of input.
 * In interactive mode, uses non-canonical (raw) mode with:
 *   - Up/Down arrows for history navigation
 *   - Tab for directory autocomplete / suggestions
 *   - Left/Right arrows, Home, End, Delete, Backspace
 *   - Ctrl-C to cancel line, Ctrl-D for EOF
 * In non-interactive mode, falls back to standard line reading.
 * Returns dynamically allocated string, or NULL on EOF.
 */
char *line_edit_read(const char *prompt);

void history_add(const char *line);

#endif /* LINE_EDIT_H */
