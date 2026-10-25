/* quit.c — the one exit-request flag; see quit.h for the contract. */

#include "quit.h"

#include <signal.h> /* sig_atomic_t */

/* One storage cell, the whole state: written only by quit_request
 * (one store, guardable), readable anywhere — safe inside a signal
 * handler.
 */
static volatile sig_atomic_t quit_cause_cell = QUIT_NONE;

void quit_request(enum quit_cause cause)
{
	if (cause != QUIT_NONE && quit_cause_cell == QUIT_NONE)
		quit_cause_cell = cause;
}

int quit_pending(void)
{
	return quit_cause_cell != QUIT_NONE;
}

enum quit_cause quit_cause(void)
{
	return (enum quit_cause)quit_cause_cell;
}
