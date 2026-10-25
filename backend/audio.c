/* audio.c — miniaudio device, or silence. See audio.h.
 *
 * The device is opened at the engine's own configured rate
 * (snd_samplerate); where the hardware disagrees, miniaudio converts
 * internally, so the mixer always runs at one rate. The callback is
 * miniaudio's own thread: it pulls from the mixer and nothing else,
 * so a stuck or absent device can only cost sound, never game time.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"

#include "miniaudio.h"

/* The engine's slice size logic (i_sdlsound.c GetSliceSize): a power
 * of two not exceeding snd_maxslicetime_ms worth of frames.
 */
#define AUDIO_PERIOD_FRAMES 1024

struct audio_ma_state {
	ma_device device;
	struct mix *mix;
};

static void audio_callback(ma_device *device, void *out,
	const void *in, ma_uint32 frames)
{
	struct audio_ma_state *st = device->pUserData;

	(void)in;
	if (st && st->mix)
		mix_render(st->mix, (int16_t *)out, (int)frames);
	else
		memset(out, 0, (size_t)frames * 2 * sizeof(int16_t));
}

int audio_open(struct audio_device *ad, int rate, struct mix *mix)
{
	/* DOOMT_NOAUDIO=1 forces the silent path (useful on headless
	 * machines and in the test suite). */
	const char *noaudio = getenv("DOOMT_NOAUDIO");

	memset(ad, 0, sizeof(*ad));

	if (noaudio && *noaudio && strcmp(noaudio, "0") != 0)
		return 0;

	struct audio_ma_state *st = malloc(sizeof(*st));

	if (!st)
		return 0;
	st->mix = mix;

	ma_device_config cfg = ma_device_config_init(ma_device_type_playback);

	cfg.playback.format = ma_format_s16;
	cfg.playback.channels = 2;
	cfg.sampleRate = (ma_uint32)rate;
	cfg.dataCallback = audio_callback;
	cfg.pUserData = st;
	cfg.periodSizeInFrames = AUDIO_PERIOD_FRAMES;
	cfg.periods = 2;

	ma_result r = ma_device_init(NULL, &cfg, &st->device);

	if (r != MA_SUCCESS) {
		fprintf(stderr,
			"doomt: no audio device available (error %d); running silent\n",
			r);
		free(st);
		return 0;
	}
	r = ma_device_start(&st->device);
	if (r != MA_SUCCESS) {
		fprintf(stderr,
			"doomt: could not start audio (error %d); running silent\n",
			r);
		ma_device_uninit(&st->device);
		free(st);
		return 0;
	}

	ad->running = 1;
	ad->ma_state = st;
	return 1;
}

void audio_close(struct audio_device *ad)
{
	struct audio_ma_state *st = ad->ma_state;

	if (!ad->running || !st)
		return;
	ma_device_stop(&st->device);
	ma_device_uninit(&st->device);
	free(st);
	ad->ma_state = NULL;
	ad->running = 0;
}
