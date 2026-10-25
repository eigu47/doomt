/* oplmus.h — the pure OPL music player (topic 05).
 *
 * Doom's MUS scores in, OPL-chip samples out: this module owns the
 * emulated OPL2 (the single-file Nuked-OPL3 emulator, fetched at
 * build time), the DMX voice-allocation logic, and the instrument
 * bank read from the WAD's GENMIDI lump. It knows nothing about
 * devices or threads — callers generate samples at their own pace
 * (the audio callback in the real binary; tests assert on the
 * samples and the looping behavior, Seam 1).
 *
 * The voice allocation, frequency curve, volume mapping and
 * percussion handling are a faithful port of chocolate-doom's
 * i_oplmusic.c (GPL-2.0), driving the vanilla 1.9 DMX behavior in
 * OPL2 mode (nine voices, no pan), with the event source being our
 * direct MUS parser (mus.h) instead of Chocolate's MUS→MIDI detour —
 * the net event stream and timing (140 ticks per second) are the
 * same.
 */

#ifndef DOOMT_OPLMUS_H
#define DOOMT_OPLMUS_H

#include <stddef.h>
#include <stdint.h>

#include "opl3.h"
#include "mus.h"

/* DMX plays MUS at a fixed tick rate (the engine's mus2mid conversion
 * resolves to this rate through the MIDI tempo default).
 */
#define OPLMUS_TICK_RATE 140

/* OPL2: nine melody voices; the percussion channel shares the chip. */
#define OPLMUS_VOICES 9

/* GENMIDI layout (the bank format the WAD carries): an 8-byte header
 * "#OPL_II#", then 128 main and 47 percussion instruments of 36 bytes
 * each (two 16-byte voices plus flags, fine tuning and fixed note),
 * then the name lists. The bank must reach through the instrument
 * records; the player never touches the names.
 */
#define OPLMUS_GENMIDI_HEADER_LEN 8
#define OPLMUS_GENMIDI_NUM_INSTRS 128
#define OPLMUS_GENMIDI_NUM_PERCUSSION 47
#define OPLMUS_GENMIDI_INSTR_SIZE 36
#define OPLMUS_GENMIDI_BANK_SIZE (OPLMUS_GENMIDI_HEADER_LEN + \
	(OPLMUS_GENMIDI_NUM_INSTRS + OPLMUS_GENMIDI_NUM_PERCUSSION) * \
	OPLMUS_GENMIDI_INSTR_SIZE)

/* GENMIDI bank pointers, handed over by the caller (the glue points
 * them at the GENMIDI lump the WAD carries). */
struct oplmus_bank {
	const unsigned char *main;
	const unsigned char *percussion;
};

struct oplmus_voice {
	int index;
	int op1, op2;
	const unsigned char *current_instr;	/* 36-byte record or NULL */
	unsigned int current_instr_voice;
	struct oplmus_channel *channel;
	unsigned int key;
	unsigned int note;
	unsigned int freq;
	unsigned int note_volume;
	unsigned int car_volume;
	unsigned int mod_volume;
	unsigned int priority;
};

struct oplmus_channel {
	const unsigned char *instrument;
	unsigned int volume;
	unsigned int volume_base;
	unsigned int pan;
	int bend;
};

struct oplmus_player {
	opl3_chip chip;
	int rate;

	struct oplmus_bank bank;	/* caller-owned bank */
	struct mus_song song;	/* owned */
	int song_loaded;
	int playing, looping, paused;

	int music_volume;		/* master volume, 0-127 */
	int start_music_volume;	/* clip level for song-start volumes */

	struct oplmus_voice voices[OPLMUS_VOICES];
	struct oplmus_voice *voice_free_list[OPLMUS_VOICES];
	struct oplmus_voice *voice_alloced_list[OPLMUS_VOICES];
	int voice_free_num;
	int voice_alloced_num;

	struct oplmus_channel channels[16];

	int next_event;		/* index of the next song event */
	int tick;			/* current song tick */
	unsigned int tick_acc;	/* sample-accurate tick accumulator */
	int restart_delay;		/* samples left before a loop restart */
};

/* Bring the chip up at the given sample rate with the bank installed.
 * Returns 0 on success. The bank memory must outlive the player.
 */
int oplmus_init(struct oplmus_player *p, int rate,
	const struct oplmus_bank *bank);

/* Drop any loaded song. */
void oplmus_free(struct oplmus_player *p);

/* Parse and install a MUS score (a copy is kept). Returns 0 on
 * success, -1 when the data is not a valid MUS score (nothing is
 * loaded in that case, and the previous song remains).
 */
int oplmus_load(struct oplmus_player *p, const unsigned char *data,
	size_t len);

/* Playback controls; all safe to call with nothing loaded. */
void oplmus_play(struct oplmus_player *p, int looping);
void oplmus_stop(struct oplmus_player *p);
void oplmus_pause(struct oplmus_player *p);
void oplmus_resume(struct oplmus_player *p);

/* Master music volume, 0-127 (the engine's I_SetMusicVolume). */
void oplmus_set_volume(struct oplmus_player *p, int volume);

/* Nonzero while a song is loaded (the engine's I_MusicIsPlaying). */
int oplmus_playing(const struct oplmus_player *p);

/* Generate the next `frames` frames of interleaved stereo s16 PCM,
 * advancing the score as samples flow. When paused the chip still
 * rings but the score does not advance.
 */
void oplmus_generate(struct oplmus_player *p, int16_t *out, int frames);

#endif /* DOOMT_OPLMUS_H */
