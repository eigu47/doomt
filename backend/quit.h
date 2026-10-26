/* quit.h — the one exit-request flag for the Terminal backend
 * (deepening spec, Ticket 1).
 *
 * Every exit path — a signal from outside, Ctrl-C arriving in the key
 * byte stream, the engine's own menu quit — records its request here,
 * in one module, instead of three booleans in three modules merged in
 * a fourth. The main loop checks quit_pending() between frames.
 *
 * The first cause wins and the request cannot be taken back; writers
 * may run inside a signal handler (quit_request touches one
 * sig_atomic_t and nothing else). The enum is the flag's storage —
 * which path asked first — but no accessor reports it: callers ask the
 * one question, quit_pending().
 */

#ifndef DOOMT_QUIT_H
#define DOOMT_QUIT_H

/* Why the game should stop. QUIT_NONE is the "nothing asked yet"
 * state, not a request.
 */
enum quit_cause {
	QUIT_NONE,
	QUIT_SIGNAL,   /* SIGINT / SIGTERM from outside (term.c) */
	QUIT_CTRL_C,   /* Ctrl-C parsed from the key byte stream */
	QUIT_ENGINE,   /* the engine's menu quit (I_AtExit hook) */
};

/* Record an exit request. Idempotent: the first cause wins, later
 * requests (even from other paths) change nothing. Async-signal-safe.
 */
void quit_request(enum quit_cause cause);

/* Nonzero once any exit path has asked the game to stop. */
int quit_pending(void);

#endif /* DOOMT_QUIT_H */
