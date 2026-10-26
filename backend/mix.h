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

#include <stddef.h>
#include <stdint.h>

/* The mixer is an opaque heap handle (deepening spec, Ticket 3): the
 * mutex, the channel array and the OPL player state are the module's
 * secret, private to mix.c. The lock is unreachable from outside —
 * every entry point takes it for the length of its work.
 */
typedef struct mix mix;

/* The GENMIDI bank type is named here only as a pointer the caller
 * owns; the player header itself stays with its consumers (the engine
 * sound glue and the OPL player tests).
 */
struct oplmus_bank;

/* SFX channels handed to the engine (the engine numbers them 0-15). */
#define MIX_SFX_CHANNELS 16

/* The channel rule in one place: a channel id indexes only 0-15.
 * Everything that touches a channel by number (the mixer's own entry
 * points, the engine sound glue's bookkeeping) guards with this.
 */
static inline int mix_channel_ok(int channel)
{
	return channel >= 0 && channel < MIX_SFX_CHANNELS;
}

/* Open a mixer at the given rate. The bank attaches the OPL music
 * player (pass NULL to build the mixer with music unconfigured; the
 * bank is handed over later with mix_music_bank). Returns NULL on
 * failure (out of memory, or the player rejected the bank).
 */
mix *mix_new(int rate, const struct oplmus_bank *bank);

/* Release everything the mixer holds, then the mixer itself.
 * NULL-safe.
 */
void mix_free(mix *m);

/* Attach the OPL bank to an existing mixer (replacing any previous
 * bank), making music available.
 */
void mix_music_bank(mix *m, const struct oplmus_bank *bank);

/* Sound-effect channel controls; channel is the engine's channel id
 * (0-15), vol is 0-127 and sep is the engine's stereo separation
 * (0 = left, 128 = center, 254 = right).
 */
void mix_start_sfx(mix *m, int channel, const int16_t *pcm,
	size_t frames, int vol, int sep);
void mix_params_sfx(mix *m, int channel, int vol, int sep);
void mix_stop_sfx(mix *m, int channel);
int mix_sfx_playing(mix *m, int channel);

/* Music controls, mirroring the engine's music module contract. */
int mix_music_load(mix *m, const unsigned char *data, size_t len);
void mix_music_play(mix *m, int looping);
void mix_music_stop(mix *m);
void mix_music_pause(mix *m);
void mix_music_resume(mix *m);
void mix_music_volume(mix *m, int vol);
int mix_music_playing(mix *m);

/* Render the next `frames` frames into an interleaved stereo s16
 * buffer. Called from the device callback (and tests).
 */
void mix_render(mix *m, int16_t *out, int frames);

#endif /* DOOMT_MIX_H */
