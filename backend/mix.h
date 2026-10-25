/* mix.h — the pure audio mixer (topic 05).
 *
 * Sound-effect channels and the OPL music player in, interleaved
 * stereo samples out: this module is what the device callback runs —
 * and what the contract tests drive directly (spec, Testing
 * Decisions: Seam 1 asserts on the samples delivered to the device).
 * It owns the thread boundary between the game and the audio
 * callback: the game thread's calls (start/stop/params, music
 * controls) take one short mutex; rendering takes the same mutex; no
 * game-loop call ever waits on audio progress, only on other game
 * calls.
 */

#ifndef DOOMT_MIX_H
#define DOOMT_MIX_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "oplmus.h"

/* SFX channels handed to the engine (the engine numbers them 0-15). */
#define MIX_SFX_CHANNELS 16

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

struct mix {
	pthread_mutex_t lock;
	int rate;

	struct mix_channel ch[MIX_SFX_CHANNELS];

	struct oplmus_player music;
	int music_on;
};

/* Prepare a mixer at the given rate. The bank attaches the OPL music
 * player (pass NULL to build the mixer with music unconfigured; the
 * bank is handed over later with mix_music_bank). Returns 0 on
 * success.
 */
int mix_init(struct mix *m, int rate, const struct oplmus_bank *bank);

/* Attach the OPL bank to an existing mixer (replacing any previous
 * bank), making music available.
 */
void mix_music_bank(struct mix *m, const struct oplmus_bank *bank);

/* Release everything the mixer holds. */
void mix_shutdown(struct mix *m);

/* Sound-effect channel controls; channel is the engine's channel id
 * (0-15), vol is 0-127 and sep is the engine's stereo separation
 * (0 = left, 128 = center, 254 = right).
 */
void mix_start_sfx(struct mix *m, int channel, const int16_t *pcm,
	size_t frames, int vol, int sep);
void mix_params_sfx(struct mix *m, int channel, int vol, int sep);
void mix_stop_sfx(struct mix *m, int channel);
int mix_sfx_playing(struct mix *m, int channel);

/* Music controls, mirroring the engine's music module contract. */
int mix_music_load(struct mix *m, const unsigned char *data, size_t len);
void mix_music_play(struct mix *m, int looping);
void mix_music_stop(struct mix *m);
void mix_music_pause(struct mix *m);
void mix_music_resume(struct mix *m);
void mix_music_volume(struct mix *m, int vol);
int mix_music_playing(struct mix *m);

/* Render the next `frames` frames into an interleaved stereo s16
 * buffer. Called from the device callback (and tests).
 */
void mix_render(struct mix *m, int16_t *out, int frames);

#endif /* DOOMT_MIX_H */
