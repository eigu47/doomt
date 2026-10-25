/* mus.c — MUS byte stream → tick-positioned events. See mus.h.
 *
 * The layout mirrored here (header fields, event descriptor bits,
 * controller-number rules, the per-channel cached velocity, the
 * 7-bit little-endian timecode between blocks) is the engine's own
 * mus2mid.c reading of the DMX MUS format, with chocolate-doom's
 * strictness: a malformed event fails the whole parse rather than
 * desynchronizing the score.
 */

#include <stdlib.h>
#include <string.h>

#include "mus.h"

/* MUS event types, as the descriptor's middle three bits. */
#define MUS_RELEASEKEY 0x00
#define MUS_PRESSKEY 0x10
#define MUS_PITCHWHEEL 0x20
#define MUS_SYSTEMEVENT 0x30
#define MUS_CHANGECONTROLLER 0x40
#define MUS_SCOREEND 0x60

/* MUS controller numbers 1-9 map to these MIDI controllers (the
 * engine's controller_map; number 0 is the patch change, taken
 * separately below).
 */
static const unsigned char controller_map[] = {
	0x00, 0x20, 0x01, 0x07, 0x0A, 0x0B, 0x5B, 0x5D,
	0x40, 0x43, 0x78, 0x7B, 0x7E, 0x7F, 0x79
};

/* MUS "system" events are the valueless controllers 10-14. */
#define MUS_SYSTEM_FIRST 10
#define MUS_SYSTEM_LAST 14

struct mus_reader {
	const unsigned char *data;
	size_t len;
	size_t pos;
};

static int rd_byte(struct mus_reader *r, unsigned char *out)
{
	if (r->pos >= r->len)
		return -1;
	*out = r->data[r->pos++];
	return 0;
}

int mus_load(const unsigned char *data, size_t len, struct mus_song *out)
{
	struct mus_reader r = { data, len, 0 };
	unsigned char velocity_cache[16];
	struct mus_event *events;
	size_t events_cap;
	size_t scorestart;
	int num_events = 0;
	int tick = 0;
	unsigned char b;
	int done = 0;

	memset(out, 0, sizeof(*out));
	memset(velocity_cache, 127, sizeof(velocity_cache));

	/* The score data starts at the header's scorestart offset; the
	 * header's own length fields are informational (the engine's
	 * conversion also ignores them).
	 */
	if (len < 14)
		return -1;
	if (memcmp(data, "MUS\x1a", 4) != 0)
		return -1;
	scorestart = (size_t)(unsigned)(data[6] | (data[7] << 8));
	if (scorestart < 14 || scorestart >= len)
		return -1;
	r.pos = scorestart;

	/* Each event takes at least one descriptor byte, so the score
	 * region bounds the event count.
	 */
	events_cap = len - scorestart;
	events = malloc(events_cap * sizeof(struct mus_event));
	if (!events)
		return -1;

	while (!done) {
		unsigned char desc, type;
		int channel;

		if (rd_byte(&r, &desc) != 0)
			goto fail;
		channel = desc & 0x0F;
		type = desc & 0x70;

		/* Room for one more event is guaranteed by events_cap. */
		struct mus_event *ev = &events[num_events];
		ev->tick = tick;
		ev->channel = (unsigned char)channel;
		ev->key = 0;
		ev->value = 0;

		switch (type) {
		case MUS_RELEASEKEY: {
			unsigned char key;

			if (rd_byte(&r, &key) != 0)
				goto fail;
			ev->type = MUS_EVENT_RELEASE;
			ev->key = key & 0x7F;
			break;
		}

		case MUS_PRESSKEY: {
			unsigned char key;

			if (rd_byte(&r, &key) != 0)
				goto fail;
			/* A high bit on the key byte means a velocity byte
			 * follows and updates this channel's cached
			 * velocity.
			 */
			if (key & 0x80) {
				unsigned char vel;

				if (rd_byte(&r, &vel) != 0)
					goto fail;
				velocity_cache[channel] = vel & 0x7F;
			}
			ev->type = MUS_EVENT_PRESS;
			ev->key = key & 0x7F;
			ev->value = velocity_cache[channel];
			break;
		}

		case MUS_PITCHWHEEL: {
			unsigned char bend;

			if (rd_byte(&r, &bend) != 0)
				goto fail;
			ev->type = MUS_EVENT_BEND;
			ev->value = bend;
			break;
		}

		case MUS_SYSTEMEVENT: {
			unsigned char controller;

			if (rd_byte(&r, &controller) != 0)
				goto fail;
			if (controller < MUS_SYSTEM_FIRST ||
				controller > MUS_SYSTEM_LAST)
				goto fail;
			/* Valueless controllers: carried as controller
			 * events with value 0 (only the all-notes-off
			 * number is acted on downstream).
			 */
			ev->type = MUS_EVENT_CONTROLLER;
			ev->key = controller_map[controller];
			break;
		}

		case MUS_CHANGECONTROLLER: {
			unsigned char controller, value;

			if (rd_byte(&r, &controller) != 0 ||
				rd_byte(&r, &value) != 0)
				goto fail;
			if (controller == 0) {
				/* Controller 0 is the patch change; the
				 * instrument number is 7-bit.
				 */
				ev->type = MUS_EVENT_INSTRUMENT;
				ev->value = value & 0x7F;
			} else {
				if (controller < 1 || controller > 9)
					goto fail;
				/* Vanilla quirk the engine's converter also
				 * fixes: controller values may be 8-bit;
				 * clamp to 0x7F.
				 */
				if (value & 0x80)
					value = 0x7F;
				ev->type = MUS_EVENT_CONTROLLER;
				ev->key = controller_map[controller];
				ev->value = value;
			}
			break;
		}

		case MUS_SCOREEND:
			ev->type = MUS_EVENT_END;
			done = 1;
			break;

		default:
			goto fail;
		}

		num_events++;

		/* A descriptor without the high bit continues the block:
		 * events in one block all fire at the same tick. With the
		 * high bit, a timecode follows (unless the score just
		 * ended) advancing to the next block's tick.
		 */
		if (desc & 0x80) {
			unsigned int timedelay = 0;

			if (done)
				break;
			for (;;) {
				if (rd_byte(&r, &b) != 0)
					goto fail;
				timedelay = timedelay * 128 + (b & 0x7F);
				if (!(b & 0x80))
					break;
			}
			tick += (int)timedelay;
		}
	}

	out->events = events;
	out->num_events = num_events;
	return 0;

fail:
	free(events);
	return -1;
}

void mus_free(struct mus_song *song)
{
	free(song->events);
	song->events = NULL;
	song->num_events = 0;
}
