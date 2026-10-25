/* input.h — the pure input half of the Terminal backend (topic 03).
 *
 * Raw key byte stream in, engine key events out: this module knows
 * nothing about terminals, file descriptors, or clocks — callers hand
 * it the bytes the terminal sent (one read() worth at a time) and a
 * current time in milliseconds (a fake one in tests), and get back
 * doomgeneric key events (spec, Testing Decisions: Seam 1).
 *
 * It tracks press and release per key, which a terminal only gives you
 * in a few different shapes, so all are handled from the same
 * byte stream (distinguished by the byte stream itself, no capability
 * probe needed):
 *
 *   - Kitty keyboard protocol CSI u sequences (we request all-keys-as-
 *     codes with event types: press 1 / repeat 2 / release 3) — real
 *     release events; repeats are ignored because the engine holds
 *     keys by state between down and up. With event types on, arrows
 *     (and Home/End/tilde keys) arrive in the legacy CSI form carrying
 *     the event as a sub-parameter (`CSI 1;1:3A` = up-arrow release);
 *     those are honored with the same exact dispatch.
 *   - Untyped legacy bytes and CSI/SS3 sequences (arrows, F-keys) — no
 *     release events, so a press schedules a timed release (~2-3
 *     frames) that terminal auto-repeat keeps extending: the release
 *     only lands after the repeats stop. This is the auto-repeat
 *     disambiguation.
 *
 * The layout is doomt's default control scheme (spec, Input decision):
 * WASD move/strafe, arrows turn/step, Space/Ctrl fire, E use, Shift
 * run, 1-7 weapons, Escape menu — mapped onto the engine's virtual
 * keys, since those are what the engine binds verbs to.
 *
 * One real limitation: a bare Shift or Ctrl sends no bytes on legacy
 * terminals, so run/ctrl-fire are exact only under the kitty protocol;
 * legacy players get Space to fire and Shift-letters still produce the
 * uppercase byte. The fixed v1 layout accepts this (no remapping).
 */

#ifndef DOOMT_INPUT_H
#define DOOMT_INPUT_H

#include <stddef.h>
#include <stdint.h>

#include "doomkeys.h" /* engine key codes we emit */

/* The parser is an opaque heap handle (deepening spec, Ticket 3): the
 * escape-sequence state machine, the CSI accumulator, the held-key
 * bits, the pending-release ring, the event queue and their size
 * constants are the module's secret, private to input.c. Callers get
 * a parser with input_new, drive it with feed/poll, and release it
 * with input_free.
 */
typedef struct input_parser input_parser;

/* One key event as the DG_GetKey contract wants it: pressed 1 = down,
 * 0 = up; key is a doomkeys.h code.
 */
struct input_key_event {
	int pressed;
	unsigned char key;
};

/* Open a parser in its just-opened state. Returns NULL when the
 * allocation fails.
 */
input_parser *input_new(void);

/* Release a parser (and everything it holds). NULL-safe. */
void input_free(input_parser *p);

/* Feed bytes the terminal sent (however many arrived) at time now_ms.
 * Events land in the queue; poll delivers them.
 */
void input_feed(input_parser *p, const unsigned char *buf, size_t n,
	uint32_t now_ms);

/* Pull the next event: expires timed releases and a timed-out lone
 * Escape (legacy path), then hands back one queued event. Returns 1
 * when an event was delivered, 0 when the parser is idle.
 */
int input_poll(input_parser *p, uint32_t now_ms,
	struct input_key_event *ev);

/* Nonzero once Ctrl-C has been seen (byte 3, or kitty Ctrl-C). */
int input_exit_requested(const input_parser *p);

/* The layout mapping: one physical key (ASCII byte or kitty protocol
 * key code) to the engine key it plays as. Returns 0 for keys with no
 * binding (modifiers, unbound letters) — no event is sent for them.
 */
unsigned char input_layout_key(int code);

#endif /* DOOMT_INPUT_H */
