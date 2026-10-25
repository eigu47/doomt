/* sfxpcm.c — Doom DS-lump → PCM, ported from chocolate-doom's
 * i_sdlsound.c (GPL-2.0), which is also what the engine's own
 * i_sdlsound.c carries. See sfxpcm.h for the contract.
 *
 * Behavior notes carried over verbatim from upstream:
 *   - only format 0x0003 (8-bit samples) is accepted; Doom's own DS
 *     lumps are all this format
 *   - the DMX library skips the first 16 and last 16 bytes of the
 *     lump ("reason unknown" upstream) and lumps shorter than 48
 *     samples are rejected
 *   - the 8→16-bit expansion doubles the byte into both halves of a
 *     16-bit word (sample = byte * 257 - 32768)
 *   - a one-pole low-pass at the original sound's Nyquist rate smooths
 *     the upsampling noise
 */

#include <stdlib.h>
#include <string.h>

#include "sfxpcm.h"

int sfx_pcm_decode(const unsigned char *lump, size_t lumplen,
	int out_rate, struct sfx_pcm *out)
{
	size_t length, expanded_length;
	int samplerate, expand_ratio;
	float dt, rc, alpha;
	int16_t *samples;

	out->samples = NULL;
	out->frames = 0;

	if (out_rate <= 0)
		return -1;

	/* Check the header, and ensure this is a valid sound. */
	if (lumplen < 8 || lump[0] != 0x03 || lump[1] != 0x00)
		return -1;

	/* 16-bit big-endian sample rate field, 32-bit length field. */
	samplerate = (lump[3] << 8) | lump[2];
	length = ((size_t)lump[7] << 24) | ((size_t)lump[6] << 16) |
		((size_t)lump[5] << 8) | (size_t)lump[4];

	/* If the header claims more samples than the lump holds, or fewer
	 * than DMX's 48-sample floor, the lump is invalid.
	 */
	if (samplerate <= 0 || length > lumplen - 8 || length <= 48)
		return -1;

	/* The DMX sound library skips the first 16 and last 16 bytes of
	 * the lump; the 8-byte header sits before the skipped region, so
	 * the samples start 24 bytes in.
	 */
	lump += 16;
	length -= 32;
	lump += 8;

	expanded_length = (length * (size_t)out_rate) / (size_t)samplerate;
	if (expanded_length == 0)
		return -1;
	samples = malloc(expanded_length * sizeof(int16_t));
	if (!samples)
		return -1;

	/* Upsample to the mixer rate: nearest source sample, expanded
	 * 8→16 bits.
	 */
	expand_ratio = (int)((length << 8) / expanded_length);
	for (size_t i = 0; i < expanded_length; i++) {
		size_t src = ((size_t)i * (size_t)expand_ratio) >> 8;
		int sample = (int)lump[src] | ((int)lump[src] << 8);

		sample -= 32768;
		samples[i] = (int16_t)sample;
	}

	/* Low-pass filter to the source's half sample rate (Nyquist),
	 * smoothing the high-frequency noise of the naive conversion.
	 * Upstream filters the stereo pair with a stride of 2; this
	 * mono buffer uses the previous sample.
	 */
	dt = 1.0f / (float)out_rate;
	rc = 1.0f / (3.14f * (float)samplerate);
	alpha = dt / (rc + dt);
	for (size_t i = 1; i < expanded_length; i++) {
		samples[i] = (int16_t)(alpha * (float)samples[i] +
			(1.0f - alpha) * (float)samples[i - 1]);
	}

	out->samples = samples;
	out->frames = expanded_length;
	return 0;
}
