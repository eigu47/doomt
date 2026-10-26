/* audio.h — the audio device half of the backend (topic 05).
 *
 * One audio stream carries everything the engine plays: Doom's PCM
 * sound effects and OPL music are rendered by the pure mixer (mix.h)
 * and delivered by miniaudio, the single-file OS-audio library
 * compiled into the binary (no system dependencies). The device runs
 * on its own callback thread and never blocks the game loop: the game
 * thread only ever touches the mixer's short critical sections.
 *
 * When there is no audio device — headless servers, SSH, CI, or
 * DOOMT_NOAUDIO set — the game degrades to silence and runs: opening
 * returns the silent mode and nothing renders. Sound never prevents
 * the game from running.
 */

#ifndef DOOMT_AUDIO_H
#define DOOMT_AUDIO_H

/* The full mixer type is pulled in for the render contract below; the
 * device only ever calls mix_render through the pointer (the closed
 * mixer is otherwise none of the device's business).
 */
#include "mix.h"

struct audio_device {
	int running;		/* device callbacks active */
	/* miniaudio state; opaque here. */
	void *ma_state;
};

/* Open the audio output for the mixer. Returns 1 with the device
 * running, 0 when the game must run silent (no device available, or
 * DOOMT_NOAUDIO set).
 */
int audio_open(struct audio_device *ad, int rate, mix *mixer);

/* Close the audio output. Safe on a silent device. */
void audio_close(struct audio_device *ad);

#endif /* DOOMT_AUDIO_H */
