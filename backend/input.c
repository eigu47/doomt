/* input.c — the pure input parser; see input.h for the contract. */

#include "input.h"

#include <stdlib.h>
#include <string.h>

/* Queued events pending delivery into the engine (DG_GetKey drains
 * them one per call; the engine polls every tic). If a paste or burst
 * overflows, the oldest event is dropped.
 */
#define INPUT_QUEUE_MAX 128

/* Keys with a timed release outstanding in the legacy path. */
#define INPUT_PENDING_MAX 16

/* The parser state: private since deepening ticket 03 (the header
 * publishes only the opaque handle). Driven entirely by feed/poll.
 */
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

/* Timed-release tuning (legacy path; kitty gives exact releases).
 *
 * Terminal auto-repeat runs at 30-50ms intervals; the release must be
 * far enough out that a repeat lands before it, but short enough that
 * letting go stops the movement within a frame or two. Arrows get a
 * slightly longer window (smooth held-turning beats menu snap); this
 * mirrors the reference implementation's tested numbers.
 */
#define RELEASE_MS_PLAIN 50
#define RELEASE_MS_ARROW 80

/* A lone Escape in the legacy path stands alone after this long. */
#define ESC_TIMEOUT_MS 150

static int is_held(const input_parser *p, unsigned char key)
{
	return (p->held[key / 64] >> (key % 64)) & 1;
}

static void mark_held(input_parser *p, unsigned char key)
{
	p->held[key / 64] |= (uint64_t)1 << (key % 64);
}

static void unmark_held(input_parser *p, unsigned char key)
{
	p->held[key / 64] &= ~((uint64_t)1 << (key % 64));
}

static void push_event(input_parser *p, int pressed, unsigned char key)
{
	if (p->q_len >= INPUT_QUEUE_MAX) {
		/* Overflow: drop the oldest event to make room. A lost
		 * up would stick a key forever, so both ends of the
		 * ring move together.
		 */
		p->q_head = (p->q_head + 1) % INPUT_QUEUE_MAX;
		p->q_len--;
	}
	int slot = (p->q_head + p->q_len) % INPUT_QUEUE_MAX;
	p->queue[slot].pressed = pressed;
	p->queue[slot].key = key;
	p->q_len++;
}

/* Find the pending timed release for key, or -1. */
static int find_pending(const input_parser *p, unsigned char key)
{
	for (int i = 0; i < p->pending_len; i++)
		if (p->pending[i].key == key)
			return i;
	return -1;
}

static void schedule_release(input_parser *p, unsigned char key,
	uint32_t now_ms)
{
	uint32_t delay = (key == KEY_UPARROW || key == KEY_DOWNARROW ||
		key == KEY_LEFTARROW || key == KEY_RIGHTARROW)
		? RELEASE_MS_ARROW
		: RELEASE_MS_PLAIN;

	int i = find_pending(p, key);
	if (i < 0 && p->pending_len < INPUT_PENDING_MAX) {
		i = p->pending_len++;
		p->pending[i].key = key;
	}
	if (i >= 0)
		p->pending[i].deadline = now_ms + delay;
}

/* The legacy path's press: every key byte is a keydown (vanilla
 * BIOS-repeat semantics — a terminal's auto-repeat is just more
 * keydowns, and duplicate downs are what make menus step while
 * holding), while the only up is the timed release: scheduled fresh
 * by every byte, so it lands once the repeats stop. An explicit up
 * here would flip the engine's held state off within the same tic
 * (I_GetEvent stops at the first keyup) and holding would never move.
 */
static void legacy_press(input_parser *p, unsigned char key,
	uint32_t now_ms)
{
	push_event(p, 1, key);
	mark_held(p, key);
	schedule_release(p, key, now_ms);
}

input_parser *input_new(void)
{
	/* Zeroed, exactly as the old input_init's memset: an all-zero
	 * parser is the just-opened state (ground state, empty rings).
	 */
	return calloc(1, sizeof(input_parser));
}

void input_free(input_parser *p)
{
	free(p);
}

int input_exit_requested(const input_parser *p)
{
	return p->exit_requested;
}

/* --- Kitty keyboard protocol ------------------------------------------- */

/* Kitty key codes beyond ASCII. */
#define KITK_LEFT_SHIFT 57441
#define KITK_LEFT_CTRL 57442
#define KITK_LEFT_ALT 57443
#define KITK_RIGHT_SHIFT 57447
#define KITK_RIGHT_CTRL 57448
#define KITK_RIGHT_ALT 57449
#define KITK_BACKSPACE 65288

static unsigned char kitty_arrow(int code)
{
	switch (code) {
	/* The 2021 spec's PUA codepoints for arrows — retired later, but
	 * some terminals may still send them. The current spec encodes
	 * arrows as CSI 1;<mods>:<event> A/B/C/D (handled in the CSI
	 * final-byte branch). */
	case 57350: return KEY_LEFTARROW;
	case 57351: return KEY_RIGHTARROW;
	case 57352: return KEY_UPARROW;
	case 57353: return KEY_DOWNARROW;
	case 57354: return KEY_PGUP;
	case 57355: return KEY_PGDN;
	default: return 0;
	}
}

static unsigned char kitty_modifier(int code)
{
	switch (code) {
	case KITK_LEFT_SHIFT:
	case KITK_RIGHT_SHIFT:
		return KEY_RSHIFT;
	case KITK_LEFT_CTRL:
	case KITK_RIGHT_CTRL:
		return KEY_FIRE; /* Ctrl fires, per doomt's layout */
	case KITK_LEFT_ALT:
	case KITK_RIGHT_ALT:
		return KEY_RALT; /* Alt+arrow strafes, engine-side */
	default: return 0;
	}
}

/* The press/repeat/release dispatch shared by every event-carrying
 * encoding: the engine holds keys by state between down and up, so a
 * repeat is neither needed nor wanted, and an exact release is what
 * makes held keys stop the moment they are lifted.
 */
static void kitty_dispatch(input_parser *p, unsigned char key,
	int type)
{
	if (type == 1) {
		if (!is_held(p, key)) {
			push_event(p, 1, key);
			mark_held(p, key);
		}
	} else if (type == 3) {
		push_event(p, 0, key);
		unmark_held(p, key);
		int i = find_pending(p, key);
		if (i >= 0) {
			p->pending[i] = p->pending[p->pending_len - 1];
			p->pending_len--;
		}
	}
}

/* The typed-event dispatch, shared verbatim by the three final-byte
 * branches that can carry kitty event types in legacy form (arrows,
 * Home/End, tilde keys): when a second parameter carries a
 * sub-parameter, the press/repeat/release is exact; without one, the
 * sequence stays on the timed release.
 */
static void typed_dispatch(input_parser *p, unsigned char key,
	uint32_t now_ms)
{
	if (p->parm_count > 1 && p->subs[1] != 0)
		kitty_dispatch(p, key, p->subs[1]);
	else
		legacy_press(p, key, now_ms);
}

/* CSI u event: keycode in parms[0]; when a second parameter exists its
 * sub-parameter is the event type (1 press, 2 repeat, 3 release).
 */
static void kitty_event(input_parser *p)
{
	if (p->parm_count < 1)
		return;

	int code = p->parms[0];
	int type = p->parm_count > 1 && p->subs[1] != 0 ? p->subs[1] : 1;

	/* Ctrl-C wants out now, regardless of layout. */
	if (code == 'c' && p->parm_count > 1 && (p->parms[1] - 1) & 4) {
		p->exit_requested = 1;
		return;
	}

	unsigned char key = kitty_arrow(code);
	if (!key)
		key = kitty_modifier(code);
	if (!key)
		key = input_layout_key(code);
	if (!key)
		return;

	kitty_dispatch(p, key, type);
}

/* --- State machine ------------------------------------------------------ */

static void parse_byte(input_parser *p, unsigned char ch,
	uint32_t now_ms)
{
	if (ch == 3) { /* Ctrl-C: quit now */
		p->exit_requested = 1;
		return;
	}

	switch (p->state) {
	case INPUT_GROUND:
		if (ch == 27) {
			p->state = INPUT_ESC;
			p->esc_seen_at = now_ms;
			p->esc_pending = 1;
		} else {
			unsigned char key = input_layout_key(ch);

			if (key)
				legacy_press(p, key, now_ms);
		}
		break;

	case INPUT_ESC:
		if (ch == 27) {
			/* A real Escape pressed while another is pending:
			 * deliver the first, and let the second pend (if
			 * nothing follows it, its timeout re-presses it —
			 * the held/deadline branch merges that safely).
			 */
			legacy_press(p, KEY_ESCAPE, now_ms);
			p->esc_seen_at = now_ms;
		} else if (ch == '[') {
			p->state = INPUT_CSI;
			p->parm = 0;
			p->parm_count = 0;
			p->sub_of_current = 0;
			p->prefix = 0;
			memset(p->subs, 0, sizeof(p->subs));
		} else if (ch == 'O') {
			p->state = INPUT_SS3;
		} else {
			/* Not a sequence: the Escape was the key. */
			p->esc_pending = 0;
			p->state = INPUT_GROUND;
			legacy_press(p, KEY_ESCAPE, now_ms);
			if (ch >= 32 && ch < 127) {
				unsigned char key = input_layout_key(ch);

				if (key)
					legacy_press(p, key, now_ms);
			}
		}
		break;

	case INPUT_SS3:
		p->state = INPUT_GROUND;
		switch (ch) {
		case 'A': legacy_press(p, KEY_UPARROW, now_ms); break;
		case 'B': legacy_press(p, KEY_DOWNARROW, now_ms); break;
		case 'C': legacy_press(p, KEY_RIGHTARROW, now_ms); break;
		case 'D': legacy_press(p, KEY_LEFTARROW, now_ms); break;
		case 'H': legacy_press(p, KEY_HOME, now_ms); break;
		case 'F': legacy_press(p, KEY_END, now_ms); break;
		case 'P': legacy_press(p, KEY_F1, now_ms); break;
		case 'Q': legacy_press(p, KEY_F2, now_ms); break;
		case 'R': legacy_press(p, KEY_F3, now_ms); break;
		case 'S': legacy_press(p, KEY_F4, now_ms); break;
		default: break; /* unmapped SS3 key */
		}
		break;

	case INPUT_CSI:
		if (ch == '?' || ch == '>' || ch == '<') {
			p->prefix = (char)ch;
		} else if (ch >= '0' && ch <= '9') {
			p->parm = p->parm * 10 + (ch - '0');
		} else if (ch == ';' || ch == ':') {
			/* End a parameter segment. A ':' ends a parameter's
			 * main value and starts its sub-parameters (kitty:
			 * `CSI 119;1:3u` = W, shift, release); a ';' ends a
			 * whole parameter.
			 */
			if (p->parm_count < 8) {
				if (p->sub_of_current == 0)
					p->parms[p->parm_count] = (int)p->parm;
				else
					p->subs[p->parm_count] = (int)p->parm;
			}
			p->parm = 0;
			if (ch == ';') {
				/* Clamp: extra parameters drop, slots
				 * guarded above.
				 */
				if (p->parm_count < 8)
					p->parm_count++;
				p->sub_of_current = 0;
			} else {
				p->sub_of_current = 1;
			}
		} else {
			/* Final byte: complete the last parameter. */
			if (p->parm_count < 8) {
				if (p->sub_of_current == 0)
					p->parms[p->parm_count] = (int)p->parm;
				else
					p->subs[p->parm_count] = (int)p->parm;
			}
			p->parm_count++;
			p->parm = 0;

			if (p->prefix == 0 && ch == 'u') {
				kitty_event(p);
			} else if (p->prefix == 0 && ch >= 'A' && ch <= 'D') {
				/* Arrow sequences. (Not the layout
				 * table: the byte 'A' is the letter
				 * key, CSI A is the arrow.)
				 *
				 * With event types reported (kitty
				 * flag 2), the arrow press/repeat/
				 * release arrives HERE, in the legacy
				 * form with the event as a sub-
				 * parameter (`CSI 1;1:3A` = up-arrow
				 * release): the parameters are the
				 * only release information this
				 * encoding can carry. Honor it —
				 * pushing these through the timed-
				 * release path makes holds nudge-
				 * stop-resume and the release byte
				 * re-press. An untyped sequence
				 * (`CSI A`, or `CSI 1;2A` from a
				 * terminal without flag 2) stays on
				 * the timed release.
				 */
				static const unsigned char arrows[4] = {
					KEY_UPARROW, KEY_DOWNARROW,
					KEY_RIGHTARROW, KEY_LEFTARROW
				};
				unsigned char key = arrows[ch - 'A'];

				typed_dispatch(p, key, now_ms);
			} else if (p->prefix == 0 && (ch == 'H' || ch == 'F')) {
				unsigned char key =
					ch == 'H' ? KEY_HOME : KEY_END;

				typed_dispatch(p, key, now_ms);
			} else if (p->prefix == 0 && ch == '~') {
				unsigned char key = 0;

				switch (p->parms[0]) {
				case 1: key = KEY_HOME; break;
				case 2: key = KEY_INS; break;
				case 3: key = KEY_DEL; break;
				case 4: key = KEY_END; break;
				case 5: key = KEY_PGUP; break;
				case 6: key = KEY_PGDN; break;
				case 15: key = KEY_F5; break;
				case 17: key = KEY_F6; break;
				case 18: key = KEY_F7; break;
				case 19: key = KEY_F8; break;
				case 20: key = KEY_F9; break;
				case 21: key = KEY_F10; break;
				case 23: key = KEY_F11; break;
				case 24: key = KEY_F12; break;
				}
				if (!key)
					; /* unhandled ~ key: swallow */
				else
					typed_dispatch(p, key, now_ms);
			}
			/* Everything else (queries, reports, modes) is a
			 * response to someone else's request: swallow it.
			 */
			p->state = INPUT_GROUND;
			p->esc_pending = 0;
		}
		break;
	}
}

void input_feed(input_parser *p, const unsigned char *buf, size_t n,
	uint32_t now_ms)
{
	for (size_t i = 0; i < n; i++)
		parse_byte(p, buf[i], now_ms);
}

int input_poll(input_parser *p, uint32_t now_ms,
	struct input_key_event *ev)
{
	/* A lone Escape becomes a key press once it times out. */
	if (p->state == INPUT_ESC && p->esc_pending &&
		(uint32_t)(now_ms - p->esc_seen_at) >= ESC_TIMEOUT_MS) {
		p->esc_pending = 0;
		p->state = INPUT_GROUND;
		legacy_press(p, KEY_ESCAPE, now_ms);
	}

	/* Expire timed releases (legacy path). */
	for (int i = 0; i < p->pending_len;) {
		if ((int32_t)(p->pending[i].deadline - now_ms) <= 0) {
			push_event(p, 0, p->pending[i].key);
			unmark_held(p, p->pending[i].key);
			p->pending[i] = p->pending[p->pending_len - 1];
			p->pending_len--;
		} else {
			i++;
		}
	}

	if (p->q_len == 0)
		return 0;

	*ev = p->queue[p->q_head];
	p->q_head = (p->q_head + 1) % INPUT_QUEUE_MAX;
	p->q_len--;
	return 1;
}

/* --- The doomt layout --------------------------------------------------- */

unsigned char input_layout_key(int code)
{
	switch (code) {
	/* WASD: the movement verbs. The engine binds verbs to its
	 * virtual keys, so WASD plays as those.
	 */
	case 'w': case 'W': return KEY_UPARROW;
	case 's': case 'S': return KEY_DOWNARROW;
	case 'a': case 'A': return KEY_STRAFE_L;
	case 'd': case 'D': return KEY_STRAFE_R;

	/* Space and Ctrl both fire; E uses. */
	case ' ': return KEY_FIRE;
	case 'e': case 'E': return KEY_USE;

	/* Controls that are their own engine key. */
	case '\r': case '\n': return KEY_ENTER;
	case '\t': return KEY_TAB;
	case 0x7f: case 65288: return KEY_BACKSPACE; /* legacy, kitty */

	/* Everything else (digits, other letters) passes through as
	 * itself: weapon keys, menu confirm 'y'/'n', cheat letters.
	 */
	default:
		if (code > 32 && code < 127)
			return (unsigned char)code;
		return 0;
	}
}
