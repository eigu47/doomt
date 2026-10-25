/* mus.h — the pure MUS parser (topic 05).
 *
 * Doom's music lumps are MUS files, the event format the DMX library
 * drives its OPL chip from. This module parses a MUS byte stream into
 * a flat, tick-positioned event list; the OPL player (oplmus.c) then
 * walks it as samples are generated. Parsing is separate from
 * synthesis so the parser is contract-testable on its own (Seam 1)
 * and looping is just rewinding the event index.
 *
 * The event semantics (which MUS controller number means patch change,
 * where velocity bytes hide, the 15-is-percussion channel) follow the
 * engine's own mus2mid.c conversion; the player consumes the same
 * events Chocolate Doom's OPL module consumes from its MIDI form.
 */

#ifndef DOOMT_MUS_H
#define DOOMT_MUS_H

#include <stddef.h>
#include <stdint.h>

/* Event kinds, in the shape the OPL player needs. */
enum mus_event_type {
	MUS_EVENT_RELEASE,	/* key off: key */
	MUS_EVENT_PRESS,	/* key on: key, value = velocity */
	MUS_EVENT_BEND,		/* pitch bend: value = raw bend byte */
	MUS_EVENT_INSTRUMENT,	/* patch change: value = instrument */
	MUS_EVENT_CONTROLLER,	/* MIDI controller: key = number, value */
	MUS_EVENT_END		/* score end */
};

struct mus_event {
	int tick;		/* song tick the event fires at (140 Hz) */
	unsigned char type;
	unsigned char channel;	/* MUS channel, 0-15; 15 is percussion */
	unsigned char key;
	unsigned char value;
};

struct mus_song {
	struct mus_event *events;
	int num_events;
};

/* Parse a MUS score. Returns 0 on success (out->events owned by the
 * caller; free with mus_free), -1 when the data is not a valid MUS
 * score (bad magic, malformed event, truncation) — the caller then
 * simply has no song to play.
 */
int mus_load(const unsigned char *data, size_t len, struct mus_song *out);

/* Release a parsed song's events. Safe on a zeroed song. */
void mus_free(struct mus_song *song);

#endif /* DOOMT_MUS_H */
