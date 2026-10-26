/* mix.c — channels and music into one stereo stream. See mix.h.
 *
 * The volume/panning split follows the engine's own sound module
 * (chocolate-doom's i_sdlsound.c): left = (254 - sep) * vol / 127,
 * right = sep * vol / 127, each clamped to 0-255; the mixer carries
 * them as 0-256 gains so a centered, full-volume channel mixes at
 * unity.
 */

#include <stdlib.h>
#include <string.h>

#include "mix.h"

#include "oplmus.h"

#include <pthread.h>

/* One playing (or idle) sound-effect channel. PCM arrives already
 * resampled to the mixer rate (sfxpcm.c), so a channel is a read
 * cursor plus per-side gains from the engine's volume/panning split.
 */
struct mix_channel {
	const int16_t *pcm;
	size_t frames;
	size_t pos;
	unsigned int gain_l, gain_r;	/* 0-256 */
	int playing;
};

/* The mixer's secret (deepening spec, Ticket 3): the lock, the
 * channels and the OPL player state. The engine's sound modules and
 * the device callback see only the opaque handle.
 */
struct mix {
	pthread_mutex_t lock;
	int rate;

	struct mix_channel ch[MIX_SFX_CHANNELS];

	struct oplmus_player music;
	int music_on;
};

/* The engine's separation extreme (254, not 255) and the mapping
 * into per-side gains.
 */
static void split_gains(int vol, int sep, unsigned int *gl,
	unsigned int *gr)
{
	int left, right;

	vol = (vol < 0) ? 0 : (vol > 127 ? 127 : vol);
	sep = (sep < 0) ? 0 : (sep > 254 ? 254 : sep);

	left = ((254 - sep) * vol) / 127;
	right = (sep * vol) / 127;

	/* 0-255 side gains, scaled up to 0-256 so full volume is unity. */
	left = (left < 0) ? 0 : (left > 255 ? 255 : left);
	right = (right < 0) ? 0 : (right > 255 ? 255 : right);
	*gl = (unsigned int)left * 256 / 255;
	*gr = (unsigned int)right * 256 / 255;
}

/* The channel rule one file above (mix.h, mix_channel_ok) says which
 * channel ids index m->ch; every sfx entry point guards with it.
 */

mix *mix_new(int rate, const struct oplmus_bank *bank)
{
	mix *m = calloc(1, sizeof(*m));

	if (!m)
		return NULL;
	pthread_mutex_init(&m->lock, NULL);
	m->rate = rate;
	if (bank) {
		if (oplmus_init(&m->music, rate, bank) != 0) {
			pthread_mutex_destroy(&m->lock);
			free(m);
			return NULL;
		}
		m->music_on = 1;
	}
	return m;
}

void mix_music_bank(mix *m, const struct oplmus_bank *bank)
{
	pthread_mutex_lock(&m->lock);
	oplmus_free(&m->music);
	m->music_on = oplmus_init(&m->music, m->rate, bank) == 0;
	pthread_mutex_unlock(&m->lock);
}

/* Stop everything the mixer holds: the music player (when a bank is
 * attached) and every channel's playback. The caller holds the lock.
 */
static void mix_clear(mix *m)
{
	if (m->music_on) {
		oplmus_free(&m->music);
		m->music_on = 0;
	}
	for (int c = 0; c < MIX_SFX_CHANNELS; c++) {
		m->ch[c].playing = 0;
		m->ch[c].pcm = NULL;
	}
}

void mix_free(mix *m)
{
	if (!m)
		return;

	pthread_mutex_lock(&m->lock);
	mix_clear(m);
	pthread_mutex_unlock(&m->lock);
	pthread_mutex_destroy(&m->lock);
	free(m);
}

void mix_start_sfx(mix *m, int channel, const int16_t *pcm,
	size_t frames, int vol, int sep)
{
	if (!mix_channel_ok(channel))
		return;

	pthread_mutex_lock(&m->lock);
	struct mix_channel *c = &m->ch[channel];

	c->pcm = pcm;
	c->frames = frames;
	c->pos = 0;
	c->playing = 1;
	split_gains(vol, sep, &c->gain_l, &c->gain_r);
	pthread_mutex_unlock(&m->lock);
}

void mix_params_sfx(mix *m, int channel, int vol, int sep)
{
	if (!mix_channel_ok(channel))
		return;

	pthread_mutex_lock(&m->lock);
	struct mix_channel *c = &m->ch[channel];

	if (c->playing)
		split_gains(vol, sep, &c->gain_l, &c->gain_r);
	pthread_mutex_unlock(&m->lock);
}

void mix_stop_sfx(mix *m, int channel)
{
	if (!mix_channel_ok(channel))
		return;

	pthread_mutex_lock(&m->lock);
	m->ch[channel].playing = 0;
	m->ch[channel].pcm = NULL;
	pthread_mutex_unlock(&m->lock);
}

int mix_sfx_playing(mix *m, int channel)
{
	int playing;

	if (!mix_channel_ok(channel))
		return 0;

	pthread_mutex_lock(&m->lock);
	playing = m->ch[channel].playing;
	pthread_mutex_unlock(&m->lock);
	return playing;
}

int mix_music_load(mix *m, const unsigned char *data, size_t len)
{
	int rc;

	pthread_mutex_lock(&m->lock);
	rc = oplmus_load(&m->music, data, len);
	pthread_mutex_unlock(&m->lock);
	return rc;
}

/* The void music controls share one shape: the lock is taken for the
 * length of one player call (mix.h's locking seam). The two controls
 * that return a value (mix_music_load above, mix_music_playing below)
 * stay written out for their return values.
 */
#define MIX_MUSIC_VOID(call) do { \
	pthread_mutex_lock(&m->lock); \
	(call); \
	pthread_mutex_unlock(&m->lock); \
} while (0)

void mix_music_play(mix *m, int looping)
{
	MIX_MUSIC_VOID(oplmus_play(&m->music, looping));
}

void mix_music_stop(mix *m)
{
	MIX_MUSIC_VOID(oplmus_stop(&m->music));
}

void mix_music_pause(mix *m)
{
	MIX_MUSIC_VOID(oplmus_pause(&m->music));
}

void mix_music_resume(mix *m)
{
	MIX_MUSIC_VOID(oplmus_resume(&m->music));
}

void mix_music_volume(mix *m, int vol)
{
	MIX_MUSIC_VOID(oplmus_set_volume(&m->music, vol));
}

int mix_music_playing(mix *m)
{
	int playing;

	pthread_mutex_lock(&m->lock);
	playing = oplmus_playing(&m->music);
	pthread_mutex_unlock(&m->lock);
	return playing;
}

void mix_render(mix *m, int16_t *out, int frames)
{
	pthread_mutex_lock(&m->lock);

	for (int f = 0; f < frames; f++) {
		int32_t l = 0, r = 0;

		/* Sound effects: each channel's mono sample at its
		 * per-side gain; a channel that runs out of frames
		 * finishes (the engine's Update then sees it idle). */
		for (int c = 0; c < MIX_SFX_CHANNELS; c++) {
			struct mix_channel *ch = &m->ch[c];

			if (!ch->playing || !ch->pcm)
				continue;
			if (ch->pos >= ch->frames) {
				ch->playing = 0;
				continue;
			}
			int32_t s = ch->pcm[ch->pos++];
			l += (s * (int32_t)ch->gain_l) >> 8;
			r += (s * (int32_t)ch->gain_r) >> 8;
		}

		/* Music: the OPL player renders interleaved stereo in
		 * step with the frames consumed here. Generated even
		 * after a song ends, so release tails decay naturally. */
		if (m->music_on) {
			int16_t pair[2];

			oplmus_generate(&m->music, pair, 1);
			l += pair[0];
			r += pair[1];
		}

		out[f * 2] = (int16_t)(l < -32767 ? -32767 :
			(l > 32767 ? 32767 : l));
		out[f * 2 + 1] = (int16_t)(r < -32767 ? -32767 :
			(r > 32767 ? 32767 : r));
	}

	pthread_mutex_unlock(&m->lock);
}
