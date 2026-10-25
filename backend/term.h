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

#include "video_probe.h" /* struct video_probe: the probe answers */

/* Milliseconds to wait for an XTGETTCAP reply before giving up. Short
 * enough not to be noticed (it runs while the engine is starting up),
 * long enough to survive modest ssh latency.
 */
#define TERM_QUERY_TIMEOUT_MS 500

/* After the timeout, a reply may already be in flight (slow ssh); a
 * short drain window catches replies arriving just past the deadline.
 */
#define TERM_DRAIN_MS 50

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

/* Nonzero while the terminal is in game mode (raw mode on): the
 * condition the probe adapters and readers of stdin check before
 * touching the tty.
 */
int term_raw_active(void);

/* Ask the terminal what it can draw (tickets 07/08): send an
 * XTGETTCAP query for the RGB, Tc and Co terminfo caps and wait up to
 * timeout_ms for the reply, reading only during that window so nothing
 * leaks into the input parser. Requires raw mode (term_enter); without
 * it, and whenever nothing answers within the window, the answers
 * stay "unknown".
 *
 * Fills *out with one VIDEO_PROBE_UNKNOWN/0/1 verdict per dimension;
 * returns 0 when at least one dimension was answered, -1 when nothing
 * was. This is the impure half of the probe; the reply parsing is
 * pure (video.c).
 */
int term_query_truecolor(int timeout_ms, struct video_probe *out);

#endif /* DOOMT_TERM_H */
