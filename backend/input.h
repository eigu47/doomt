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

/* Queued events pending delivery into the engine (DG_GetKey drains
 * them one per call; the engine polls every tic). If a paste or burst
 * overflows, the oldest event is dropped.
 */
#define INPUT_QUEUE_MAX 128

/* Keys with a timed release outstanding in the legacy path. */
#define INPUT_PENDING_MAX 16

/* One key event as the DG_GetKey contract wants it: pressed 1 = down,
 * 0 = up; key is a doomkeys.h code.
 */
struct input_key_event {
	int pressed;
	unsigned char key;
};

/* The parser state. Sized once, then driven entirely by feed/poll. */
struct input_parser {
	/* Escape-sequence state machine. */
	enum { INPUT_GROUND, INPUT_ESC, INPUT_CSI, INPUT_SS3 } state;

	/* CSI accumulation: one parameter (and its first sub-parameter,
	 * the kitty event type) per slot, with the '?' '<' '>' prefix.
	 */
	unsigned int parm;
	int parms[8];
	int subs[8];
	int parm_count;
	int sub_of_current;
	char prefix;

	/* ESC pending since this time (legacy: bare Escape needs a
	 * timeout to tell it apart from an escape sequence).
	 */
	uint32_t esc_seen_at;
	int esc_pending;

	/* Timed releases (legacy path): key and when it expires. */
	struct {
		unsigned char key;
		uint32_t deadline;
	} pending[INPUT_PENDING_MAX];
	int pending_len;

	/* Keys currently held: 256 bits. Kitty releases are exact; the
	 * pending list is the legacy mirror.
	 */
	uint64_t held[4];

	/* Event queue. */
	struct input_key_event queue[INPUT_QUEUE_MAX];
	int q_head;
	int q_len;

	/* Set when the user wants out now (Ctrl-C) rather than playing on. */
	int exit_requested;
};

/* Reset the parser to its just-opened state. */
void input_init(struct input_parser *p);

/* Feed bytes the terminal sent (however many arrived) at time now_ms.
 * Events land in the queue; poll delivers them.
 */
void input_feed(struct input_parser *p, const unsigned char *buf, size_t n,
	uint32_t now_ms);

/* Pull the next event: expires timed releases and a timed-out lone
 * Escape (legacy path), then hands back one queued event. Returns 1
 * when an event was delivered, 0 when the parser is idle.
 */
int input_poll(struct input_parser *p, uint32_t now_ms,
	struct input_key_event *ev);

/* Nonzero once Ctrl-C has been seen (byte 3, or kitty Ctrl-C). */
int input_exit_requested(const struct input_parser *p);

/* The layout mapping: one physical key (ASCII byte or kitty protocol
 * key code) to the engine key it plays as. Returns 0 for keys with no
 * binding (modifiers, unbound letters) — no event is sent for them.
 */
unsigned char input_layout_key(int code);

#endif /* DOOMT_INPUT_H */
