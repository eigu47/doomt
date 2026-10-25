/* sfxpcm.h — the pure Doom sound-effect decoder (topic 05).
 *
 * A Doom digital-sound lump ("DS*" — the 8-bit DMX format the engine's
 * sfxdevice uses) in, PCM samples out at the mixer's rate. Nothing here
 * touches the audio device, the WAD, or the engine: callers hand it the
 * lump's bytes (spec, Testing Decisions: Seam 1 — audio samples are
 * asserted at this boundary, before any device exists).
 *
 * The decode is a faithful port of chocolate-doom's i_sdlsound.c
 * non-libsamplerate path (the engine's own i_sdlsound.c carries the
 * same code), GPL-2.0: header checks, the first/last 16 skipped bytes,
 * the 8→16-bit expansion, and the low-pass filter.
 */

#ifndef DOOMT_SFXPCM_H
#define DOOMT_SFXPCM_H

#include <stddef.h>
#include <stdint.h>

/* Decoded mono PCM. */
struct sfx_pcm {
	int16_t *samples;
	size_t frames;
};

/* Decode one sound lump into mono PCM at out_rate. Returns 0 on
 * success (out->samples owned by the caller, free(3) it), -1 when the
 * lump is not a valid 8-bit DMX sound (the caller then simply has no
 * sound to play, like the engine's own invalid-lump path).
 */
int sfx_pcm_decode(const unsigned char *lump, size_t lumplen,
	int out_rate, struct sfx_pcm *out);

#endif /* DOOMT_SFXPCM_H */
