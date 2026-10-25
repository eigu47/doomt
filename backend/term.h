/* term.h — the terminal's lifecycle for the Terminal backend.
 *
 * Raw-mode keyboard and terminal state save/restore. This is the one
 * deliberately impure module of the input half: everything testable
 * without a terminal lives in input.c; what lives here needs a real
 * (or pty) terminal and is covered by the pty smoke test.
 *
 * Restore is idempotent and registered with atexit(3) on enter, so
 * every exit path — menu quit, Ctrl-C, I_Error, kill -TERM — leaves
 * the terminal exactly as the caller left it. Exit requests themselves
 * go through quit.h (deepening spec, Ticket 1): the signal handler
 * below writes to the one quit flag.
 */

#ifndef DOOMT_TERM_H
#define DOOMT_TERM_H

#include <sys/types.h>
#include <stddef.h>

/* Enter game mode: raw termios on stdin (non-blocking reads), hidden
 * cursor, alternate screen buffer, kitty keyboard protocol requested.
 *
 * stdout-not-a-tty keeps the video contract (escape bytes still go to
 * stdout, e.g. piped tests); stdin-not-a-tty disables raw mode and
 * input (no keyboard to read). Returns 0, -1 when raw mode cannot be
 * entered.
 */
int term_enter(void);

/* Leave game mode: drain pending input, restore termios, show the
 * cursor, pop the protocol, leave the alternate screen. Idempotent.
 */
void term_leave(void);

/* Non-blocking read of pending stdin bytes. Returns the number of
 * bytes read (0 when none are pending), or -1 on error/EOF.
 */
ssize_t term_read_input(unsigned char *buf, size_t cap);

#endif /* DOOMT_TERM_H */
