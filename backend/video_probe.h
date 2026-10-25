/* video_probe.h — the private half of the Capability probe (tickets
 * 07/08; deepening spec, Ticket 1).
 *
 * The probe result type, and the pure reply parsing: shared by the
 * decision (video.c), the impure query that sends the bytes and waits
 * for the reply (term.c), the adapters in backend.c, and the unit
 * tests (tests/videotest.c, which compiles with -Ibackend). Not for
 * the module's callers — video.h keeps only the renderer half plus the
 * one decision call, so the probe's shape can change in one place.
 */

#ifndef DOOMT_VIDEO_PROBE_H
#define DOOMT_VIDEO_PROBE_H

#include <stddef.h>

/* Probe results, one step beyond the environment (tickets 07/08). The
 * environment can lie about truecolor — tmux drops COLORTERM in panes,
 * ssh does not forward it by default — so the layered decision asks
 * the terminal itself and lets a positive answer upgrade the mode.
 * Each dimension uses three states: -1 unknown (nothing answered),
 * 0 answered-no, 1 answered-yes.
 */
#define VIDEO_PROBE_UNKNOWN (-1)

/* One XTGETTCAP round's answers: truecolor (the RGB/Tc caps) and the
 * color count (Co/colors; 256 or better claims the middle tier).
 */
struct video_probe {
	int truecolor;
	int colors256;
};

/* The probe's neutral state: both dimensions unknown. */
#define VIDEO_PROBE_INIT { VIDEO_PROBE_UNKNOWN, VIDEO_PROBE_UNKNOWN }

/* Parse the raw reply bytes a terminal sent to the XTGETTCAP query
 * (RGB, Tc, Co — tickets 07/08), accumulating into *acc: 1 when an
 * answer says yes for a dimension (an RGB=8 reply, a Co=256 answer),
 * 0 when the terminal answered and said no, VIDEO_PROBE_UNKNOWN when
 * the buffer holds no complete reply (a query split across reads is
 * simply not parsed yet). A yes is never clobbered by a later no, so
 * per-name replies (kitty, foot) merge safely. Replies must be
 * complete (ESC \ terminated): the caller accumulates bytes and
 * re-parses until both dimensions are known or it times out.
 */
void video_parse_truecolor_reply(const unsigned char *buf, size_t n,
	struct video_probe *acc);

#endif /* DOOMT_VIDEO_PROBE_H */
