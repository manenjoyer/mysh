/*
 * signals.h - Signal setup for the shell and child processes.
 */
#ifndef SIGNALS_H
#define SIGNALS_H

#include "common.h"

int signals_init(bool interactive);
int signals_restore_child(void);
bool signals_consume_chld(void);

#endif /* SIGNALS_H */
