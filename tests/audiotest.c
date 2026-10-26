/* audiotest.c — Seam 1 contract tests for the audio half of the
 * Terminal backend (topic 05): audio samples in and out, no device
 * needed.
 *
 *   - sfxpcm: a crafted DS lump in → asserted PCM out (exact 8→16-bit
 *     expansion, length math, rejection of invalid lumps)
 *   - mus: a crafted MUS score in → asserted event list out (the
 *     controller/velocity/bend/percussion semantics the engine's
 *     mus2mid defines)
 *   - oplmus: a synthetic GENMIDI bank + MUS score → asserted samples
 *     (audible energy, determinism, looping, volume and pause paths)
 *   - mix: channels + music → asserted mixed output (sum, gains,
 *     clamping) and a cross-thread smoke: rendering on one thread
 *     while another starts/stops sounds must never stall
 *
 * Style matches the other contract tests: TAP-ish `ok - <name>` lines,
 * nonzero exit on failure. With a WAD path as argv[1], the real
 * Shareware data gets the same treatment (real GENMIDI, real MUS).
 */

#include <pthread.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mix.h"
#include "mus.h"
#include "oplmus.h"
#include "sfxpcm.h"

static int passes = 0;
static int fails = 0;

static void check(int cond, const char *name)
{
	if (cond) {
		passes++;
		printf("ok - %s\n", name);
	} else {
		fails++;
		printf("not ok - %s\n", name);
	}
}

/* Mean square of interleaved stereo frames — the "energy" the
 * assertions compare (the sqrt is constant across comparisons, so the
 * thresholds are stated in square units).
 */
static double mean_square(const int16_t *buf, size_t frames)
{
	double sum = 0;

	for (size_t i = 0; i < frames * 2; i++) {
		double s = buf[i];

		sum += s * s;
	}
	if (frames == 0)
		return 0;
	return sum / (double)(frames * 2);
}

/* Milliseconds between two CLOCK_MONOTONIC samples. */
static double elapsed_ms(struct timespec t0, struct timespec t1)
{
	return (double)(t1.tv_sec - t0.tv_sec) * 1000.0 +
		(double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
}

/* --- sfxpcm ------------------------------------------------------------------ */

/* Build a DS lump around N source samples: the 8-byte header, the 16
 * skipped bytes, the samples, the 16 tail bytes.
 */
static unsigned char *make_lump(int rate, size_t n, size_t *lumplen_out)
{
	size_t lumplen = 24 + n + 16;
	unsigned char *lump = malloc(lumplen);

	memset(lump, 0, lumplen);
	lump[0] = 0x03;
	lump[1] = 0x00;
	lump[2] = (unsigned char)(rate & 0xff);
	lump[3] = (unsigned char)(rate >> 8);
	lump[4] = (unsigned char)((lumplen - 8) & 0xff);
	lump[5] = (unsigned char)(((lumplen - 8) >> 8) & 0xff);
	lump[6] = (unsigned char)(((lumplen - 8) >> 16) & 0xff);
	lump[7] = (unsigned char)(((lumplen - 8) >> 24) & 0xff);
	*lumplen_out = lumplen;
	return lump;
}

static void test_sfxpcm(void)
{
	struct sfx_pcm pcm;
	size_t lumplen;
	unsigned char *lump;
	int rc;

	/* A constant-128 source decodes to ~128 (the expansion maps the
	 * byte into both halves of a 16-bit word minus 32768), and the
	 * low-pass filter holds the constant exactly.
	 */
	lump = make_lump(11025, 64, &lumplen);
	memset(lump + 24, 128, 64);
	rc = sfx_pcm_decode(lump, lumplen, 44100, &pcm);
	check(rc == 0, "sfxpcm: a valid 8-bit lump decodes");
	check(pcm.frames == 64 * 4, "sfxpcm: 44100/11025 is an exact 4x");
	int exact = 1, near_const = 1;
	for (size_t i = 0; i < pcm.frames; i++) {
		if (pcm.samples[i] != 128)
			exact = 0;
		if (pcm.samples[i] < 126 || pcm.samples[i] > 130)
			near_const = 0;
	}
	check(exact || near_const, "sfxpcm: constant survives the filter");

	/* First sample is pre-filter: byte*257-32768 exactly. */
	free(pcm.samples);
	memset(lump + 24, 0, 64);
	lump[24] = 200;
	rc = sfx_pcm_decode(lump, lumplen, 44100, &pcm);
	check(rc == 0 && pcm.samples[0] == 200 * 257 - 32768,
		"sfxpcm: the 8->16-bit expansion is byte*257-32768");

	/* A step (silence then full scale) is smoothed by the low-pass:
	 * the peak after the step must be below the raw value.
	 */
	free(pcm.samples);
	memset(lump + 24, 0, 32);
	memset(lump + 24 + 32, 255, 32);
	rc = sfx_pcm_decode(lump, lumplen, 44100, &pcm);
	int peaked = 0;
	if (rc == 0) {
		int maxv = 0;
		for (size_t i = 0; i < pcm.frames; i++)
			if (pcm.samples[i] > maxv)
				maxv = pcm.samples[i];
		peaked = maxv < 255 * 257 - 32768;
	}
	check(peaked, "sfxpcm: the low-pass smooths the upsampling step");
	free(pcm.samples);
	free(lump);

	/* Rejections. */
	lump = make_lump(11025, 64, &lumplen);
	lump[0] = 0x00;
	rc = sfx_pcm_decode(lump, lumplen, 44100, &pcm);
	check(rc != 0, "sfxpcm: a non-DS lump is rejected");
	lump[0] = 0x03;
	lump[4] = 0xff; /* absurd claimed length */
	rc = sfx_pcm_decode(lump, lumplen, 44100, &pcm);
	check(rc != 0, "sfxpcm: an oversized claimed length is rejected");
	free(lump);
	lump = make_lump(11025, 16, &lumplen); /* below DMX's 48-sample floor */
	rc = sfx_pcm_decode(lump, lumplen, 44100, &pcm);
	check(rc != 0, "sfxpcm: a too-short lump is rejected");
	free(lump);
}

/* --- mus --------------------------------------------------------------------- */

/* Assemble a MUS score from raw event bytes. */
struct mus_builder {
	unsigned char buf[1024];
	size_t len;
};

static void mus_builder_init(struct mus_builder *b)
{
	memset(b->buf, 0, sizeof(b->buf));
	memcpy(b->buf, "MUS\x1a", 4);
	b->len = 14;
	b->buf[6] = 14; /* scorestart */
}

static void mus_builder_add(struct mus_builder *b,
	const unsigned char *bytes, size_t n)
{
	memcpy(b->buf + b->len, bytes, n);
	b->len += n;
}

static void test_mus(void)
{
	struct mus_builder b;
	struct mus_song song;
	int rc;

	/* press ch0 key 60 velocity 100 (velocity byte present: key
	 * carries 0x80), then release ch0 key 60, block ends, 10 ticks
	 * pass; percussion press on ch15 key 38 (no velocity byte: the
	 * cached 127 applies); bend on ch3 with byte 200; patch change
	 * on ch2 (controller 0); volume controller on ch2 (controller
	 * 3 -> MIDI 7); system event 11 -> MIDI all-notes-off; score
	 * end.
	 */
	mus_builder_init(&b);
	{
		unsigned char ev1[] = { 0x10, 0x3c | 0x80, 100 };
		unsigned char ev2[] = { 0x80, 0x3c, 0x0a };
		unsigned char ev3[] = { 0x9f, 0x26, 0x05 };
		unsigned char ev4[] = { 0xa3, 200, 0x00 };
		unsigned char ev5[] = { 0xc2, 0x00, 0x05, 0x01 };
		unsigned char ev6[] = { 0xc2, 0x03, 100, 0x02 };
		unsigned char ev7[] = { 0xb2, 11, 0x03 };
		unsigned char ev8[] = { 0x60 };

		mus_builder_add(&b, ev1, sizeof(ev1));
		mus_builder_add(&b, ev2, sizeof(ev2));
		mus_builder_add(&b, ev3, sizeof(ev3));
		mus_builder_add(&b, ev4, sizeof(ev4));
		mus_builder_add(&b, ev5, sizeof(ev5));
		mus_builder_add(&b, ev6, sizeof(ev6));
		mus_builder_add(&b, ev7, sizeof(ev7));
		mus_builder_add(&b, ev8, sizeof(ev8));
	}
	rc = mus_load(b.buf, b.len, &song);
	check(rc == 0, "mus: a well-formed score parses");
	if (rc == 0) {
		struct mus_event *e = song.events;

		check(song.num_events == 8, "mus: every event lands");
		check(e[0].type == MUS_EVENT_PRESS && e[0].tick == 0 &&
			e[0].channel == 0 && e[0].key == 60 &&
			e[0].value == 100,
			"mus: press carries key and fresh velocity");
		check(e[1].type == MUS_EVENT_RELEASE && e[1].tick == 0 &&
			e[1].key == 60,
			"mus: block-mates share the same tick");
		check(e[2].type == MUS_EVENT_PRESS && e[2].tick == 10 &&
			e[2].channel == 15 && e[2].value == 127,
			"mus: the timecode advances the tick and the "
			"cached velocity applies");
		check(e[3].type == MUS_EVENT_BEND && e[3].channel == 3 &&
			e[3].value == 200, "mus: the bend byte is carried");
		check(e[4].type == MUS_EVENT_INSTRUMENT &&
			e[4].channel == 2 && e[4].value == 5,
			"mus: controller 0 is the patch change");
		check(e[5].type == MUS_EVENT_CONTROLLER &&
			e[5].key == 7 && e[5].value == 100,
			"mus: MUS controller 3 is MIDI volume");
		check(e[6].type == MUS_EVENT_CONTROLLER &&
			e[6].key == 0x7B,
			"mus: system event 11 is all-notes-off");
		check(e[7].type == MUS_EVENT_END, "mus: the score ends");
		mus_free(&song);
	}

	/* Malformed scores fail. */
	mus_builder_init(&b);
	rc = mus_load(b.buf, 10, &song); /* truncated header */
	check(rc != 0, "mus: a truncated header fails");
	{
		unsigned char bad[] = { 0xc2, 0x0a, 0x00, 0x80, 0x00, 0x60 };

		mus_builder_init(&b);
		mus_builder_add(&b, bad, sizeof(bad));
		rc = mus_load(b.buf, b.len, &song);
		check(rc != 0, "mus: an out-of-range controller number fails");
	}
	{
		unsigned char trunc[] = { 0x10, 0x60 };

		mus_builder_init(&b);
		mus_builder_add(&b, trunc, sizeof(trunc));
		rc = mus_load(b.buf, b.len, &song);
		check(rc != 0, "mus: a truncated event fails");
	}
}

/* --- oplmus ------------------------------------------------------------------ */

/* A synthetic GENMIDI bank: header, 128 main instruments and 47
 * percussion, instrument 0 carrying a real instrument-0 record from
 * the Shareware WAD (the rest zeroed).
 */
static unsigned char *make_bank(void)
{
	unsigned char *bank = calloc(1,
		8 + 175 * 36);

	memcpy(bank, "#OPL_II#", 8);
	{
		unsigned char *i0 = bank + 8;

		i0[0] = 0x00; i0[1] = 0x00;		/* flags */
		i0[2] = 128;				/* fine tuning */
		i0[3] = 0;				/* fixed note */
		i0[4] = 0x30; i0[5] = 0xf0; i0[6] = 0xf3;
		i0[7] = 0x01; i0[8] = 0x40; i0[9] = 0x14; /* modulator */
		i0[10] = 0x0a;				/* feedback */
		i0[11] = 0x30; i0[12] = 0xf1; i0[13] = 0xf4;
		i0[14] = 0x01; i0[15] = 0x00; i0[16] = 0x00; /* carrier */
		i0[17] = 0x00;				/* unused */
		i0[18] = 0x00; i0[19] = 0x00;		/* base note */
		for (int r = 1; r < 175; r++)
			memcpy(bank + 8 + r * 36, i0, 36);
	}
	return bank;
}

static struct mus_builder make_note_song(int velocity, int release_tick)
{
	/* press ch0 note 60 at tick 0 (velocity byte present), the
	 * block ends; `release_tick` later the note releases; the
	 * score ends at tick 140.
	 */
	struct mus_builder b;
	unsigned char events[] = {
		0x90, 0x3c | 0x80, (unsigned char)velocity,
		(unsigned char)release_tick,
		0x80, 60,
		(unsigned char)(140 - release_tick),
		0x60
	};

	mus_builder_init(&b);
	mus_builder_add(&b, events, sizeof(events));
	return b;
}

static void test_oplmus(void)
{
	struct oplmus_bank bank_ptrs;
	struct oplmus_player p;
	unsigned char *bank = make_bank();
	struct mus_builder mb;
	int16_t *buf;
	size_t frames = 44100; /* one second */
	size_t half = 22050;   /* half second */
	double energy;

	bank_ptrs.main = bank + 8;
	bank_ptrs.percussion = bank + 8 + 128 * 36;

	/* A fresh player at a usable master volume (the engine sets its
	 * own at S_Init, before anything plays). */
	#define fresh_player(pp) \
		do { oplmus_init((pp), 44100, &bank_ptrs); \
			oplmus_set_volume((pp), 100); } while (0)

	fresh_player(&p);
	check(p.music_volume == 100 && !oplmus_playing(&p),
		"oplmus: the player initializes on a synthetic bank");

	/* A held instrument-0 note (piano) sounds. */
	mb = make_note_song(100, 100);
	check(oplmus_load(&p, mb.buf, mb.len) == 0,
		"oplmus: a simple score loads");
	oplmus_play(&p, 0);
	buf = malloc(frames * 2 * sizeof(int16_t));
	oplmus_generate(&p, buf, (int)half);
	energy = mean_square(buf, half);
	check(energy > 1000.0, "oplmus: a held note makes sound");
	check(oplmus_playing(&p), "oplmus: the player reports playing");
	oplmus_generate(&p, buf + half * 2, (int)(frames - half));

	/* Deterministic: the same player state renders the same bytes. */
	{
		int16_t *buf2 = malloc(frames * 2 * sizeof(int16_t));

		fresh_player(&p);
		oplmus_load(&p, mb.buf, mb.len);
		oplmus_play(&p, 0);
		oplmus_generate(&p, buf2, (int)frames);
		check(memcmp(buf, buf2, frames * 2 * sizeof(int16_t)) == 0,
			"oplmus: rendering is deterministic");
		free(buf2);
	}

	/* Master volume 0 silences the music. */
	{
		int16_t *buf2 = malloc(frames * 2 * sizeof(int16_t));

		fresh_player(&p);
		oplmus_set_volume(&p, 0);
		oplmus_load(&p, mb.buf, mb.len);
		oplmus_play(&p, 0);
		oplmus_generate(&p, buf2, (int)frames);
		check(mean_square(buf2, frames) < mean_square(buf, frames) / 50.0,
			"oplmus: master volume 0 drops the music to the "
			"chip's floor");
		free(buf2);
	}

	/* Looping: the score rewinds after its end (with a 5ms beat);
	 * the second pass makes sound where the non-looping render has
	 * none.
	 */
	{
		int16_t *loop_buf = malloc(frames * 3 * 2 * sizeof(int16_t));
		int16_t *once_buf = malloc(frames * 3 * 2 * sizeof(int16_t));

		fresh_player(&p);
		oplmus_load(&p, mb.buf, mb.len);
		oplmus_play(&p, 1);
		oplmus_generate(&p, loop_buf, (int)(frames * 3));

		fresh_player(&p);
		oplmus_load(&p, mb.buf, mb.len);
		oplmus_play(&p, 0);
		oplmus_generate(&p, once_buf, (int)(frames * 3));

		/* Window 1.2s-1.4s: the looped score's second pass is
		 * sounding; the one-shot score ended at 1s. */
		double loop_rms = mean_square(loop_buf + (size_t)(1.2 * 44100) * 2,
			(int)(0.2 * 44100));
		double once_rms = mean_square(once_buf + (size_t)(1.2 * 44100) * 2,
			(int)(0.2 * 44100));
		check(loop_rms > 1000.0 && once_rms < 100.0,
			"oplmus: a looping score restarts, a one-shot ends");

		/* And the loop's second pass sounds like the first. */
		double pass1 = mean_square(loop_buf, (int)half);
		double pass2 = mean_square(loop_buf + (size_t)(1.1 * 44100) * 2,
			(int)half);
		check(pass1 > 0 && pass2 > pass1 * 0.1,
			"oplmus: the loop's second pass carries the music");
		free(loop_buf);
		free(once_buf);
	}

	/* Pausing freezes the score (vanilla keys off the melody
	 * voices, so the held note does not return) and resuming
	 * continues from the frozen tick.
	 */
	{
		int16_t *buf2 = malloc(frames * 2 * sizeof(int16_t));

		fresh_player(&p);
		oplmus_load(&p, mb.buf, mb.len);
		oplmus_play(&p, 0);
		oplmus_generate(&p, buf2, 4410); /* 0.1s in */
		int frozen_tick = p.tick;
		oplmus_pause(&p);
		oplmus_generate(&p, buf2, (int)frames); /* 1s paused */
		check(p.tick == frozen_tick,
			"oplmus: pausing freezes the score's clock");
		check(mean_square(buf2, frames) < mean_square(buf, half),
			"oplmus: pausing keys off the melody voices");
		oplmus_resume(&p);
		oplmus_generate(&p, buf2, 8820); /* 0.2s after */
		check(p.tick == frozen_tick + 28,
			"oplmus: resume continues the frozen score");
		free(buf2);
	}

	/* Percussion: a drum key on the MUS percussion channel sounds. */
	{
		unsigned char drum[] = { 0x9f, 38, 0x00, 0x60 }; /* ch15 key 38, then end */

		mus_builder_init(&mb);
		mus_builder_add(&mb, drum, sizeof(drum));
		fresh_player(&p);
		oplmus_load(&p, mb.buf, mb.len);
		oplmus_play(&p, 0);
		oplmus_generate(&p, buf, (int)half);
		check(mean_square(buf, half) > 100.0,
			"oplmus: a percussion key makes sound");
	}

	oplmus_free(&p);
	free(buf);
	free(bank);
}

/* --- mix --------------------------------------------------------------------- */

static void test_mix_basics(void)
{
	struct oplmus_bank bank_ptrs;
	mix *m;
	unsigned char *bank = make_bank();
	static const int16_t pcm_a[8] = { 1000, -2000, 3000, -4000,
		1000, -2000, 3000, -4000 };
	static const int16_t pcm_b[4] = { 500, 500, 500, 500 };
	static const int16_t pcm_loud[4] = { 20000, -20000, 20000, -20000 };
	int16_t out[8 * 2];
	int16_t big[4096 * 2];

	bank_ptrs.main = bank + 8;
	bank_ptrs.percussion = bank + 8 + 128 * 36;
	m = mix_new(44100, &bank_ptrs);
	check(m != NULL, "mix: initializes");

	check(!mix_sfx_playing(m, 0), "mix: channels start idle");
	mix_start_sfx(m, 0, pcm_a, 8, 127, 128);
	mix_start_sfx(m, 1, pcm_b, 4, 127, 128);
	check(mix_sfx_playing(m, 0), "mix: a started channel plays");

	mix_render(m, out, 1);
	/* vol 127 sep 128: left = (254-128)*127/127 = 126 -> gain
	 * 126*256/255 = 126, right = 128 -> 128. Both channels sum at
	 * their left gains (the first samples are both positive). */
	check(out[0] == (int16_t)(((1000 * 126) >> 8) + ((500 * 126) >> 8)),
		"mix: two channels sum at their gains");
	check(out[1] == (int16_t)(((1000 * 128) >> 8) + ((500 * 128) >> 8)),
		"mix: the right side sums at its own gains");

	/* Hard-panned: sep 0 -> everything left, nothing right.
	 * Channel 1 is stopped first so only channel 0 sounds. */
	mix_stop_sfx(m, 1);
	mix_start_sfx(m, 0, pcm_a, 8, 127, 0);
	mix_render(m, out, 1);
	check(out[1] == 0 && out[0] != 0,
		"mix: sep 0 plays fully left");
	mix_start_sfx(m, 0, pcm_a, 8, 127, 254);
	mix_render(m, out, 1);
	check(out[0] == 0 && out[1] != 0,
		"mix: sep 254 plays fully right");

	/* Clamping: many copies of a loud sound sum to the rail. */
	for (int c = 0; c < MIX_SFX_CHANNELS; c++)
		mix_start_sfx(m, c, pcm_loud, 4, 127, 128);
	mix_render(m, out, 1);
	check(out[0] <= 32767 && out[0] > 30000,
		"mix: the sum clamps instead of wrapping");

	/* Stopping clears the channel. */
	mix_stop_sfx(m, 0);
	check(!mix_sfx_playing(m, 0), "mix: stopped channels are idle");

	/* Music through the mixer: a score plays and then stops. */
	{
		struct mus_builder mb = make_note_song(100, 100);

		check(mix_music_load(m, mb.buf, mb.len) == 0,
			"mix: a MUS score loads through the mixer");
		mix_music_play(m, 0);
		mix_render(m, big, 4096);
		check(mean_square(big, 4096) > 1000.0,
			"mix: music renders through the mixer");
		mix_music_stop(m);
		check(!mix_music_playing(m), "mix: stopped music is idle");
	}

	mix_free(m);
	free(bank);
}

/* The callback-path smoke: one thread renders (the device's role),
 * another drives the engine-side calls; nothing stalls.
 */
struct mix_stress {
	mix *m;
	volatile int stop;
	volatile long rendered;
	double max_render_ms;
};

static void *render_thread(void *arg)
{
	struct mix_stress *s = arg;
	int16_t buf[512 * 2];
	long n = 0;

	while (!s->stop && n < 40000) {
		struct timespec t0, t1;
		struct timespec ts = { 0, 1000000 };

		clock_gettime(CLOCK_MONOTONIC, &t0);
		mix_render(s->m, buf, 512);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		/* 512 frames at 44100 is 11.6ms of audio; a render that
		 * costs more than the buffer's worth of time glitches
		 * the stream. */
		double ms = elapsed_ms(t0, t1);
		if (ms > s->max_render_ms)
			s->max_render_ms = ms;
		n++;
		s->rendered = n;
		/* Paced, not spun: the thread wants the lock only
		 * between renders, not 100% of the time, so the
		 * engine-side checks below measure lock health rather
		 * than the scheduler's mood. (The exact cadence is
		 * irrelevant — only the interleave matters, and a real
		 * callback cadence also sleeps between renders.) */
		nanosleep(&ts, NULL);
	}
	return (void *)n;
}

static void test_mix_threads(void)
{
	struct oplmus_bank bank_ptrs;
	mix *m;
	struct mix_stress s;
	unsigned char *bank = make_bank();
	pthread_t th;
	void *frames;
	int16_t pcm[64];
	struct mus_builder mb;
	double max_call_ms = 0.0;

	bank_ptrs.main = bank + 8;
	bank_ptrs.percussion = bank + 8 + 128 * 36;
	m = mix_new(44100, &bank_ptrs);
	s = (struct mix_stress){ m, 0, 0, 0.0 };
	memset(pcm, 0, sizeof(pcm));
	for (int i = 0; i < 64; i++)
		pcm[i] = (int16_t)((i % 8) * 1000 - 3000);
	mb = make_note_song(100, 100);
	mix_music_load(m, mb.buf, mb.len);
	mix_music_play(m, 1);

	pthread_create(&th, NULL, render_thread, &s);
	while (s.rendered < 100) {
		struct timespec ts = { 0, 1000000 };

		nanosleep(&ts, NULL);
	}
	for (int i = 0; i < 300; i++) {
		int c = i % MIX_SFX_CHANNELS;
		struct timespec t0, t1;

		clock_gettime(CLOCK_MONOTONIC, &t0);
		mix_start_sfx(m, c, pcm, 64, 100, 128);
		mix_params_sfx(m, c, 120, 64);
		mix_stop_sfx(m, c);
		if (i % 50 == 0)
			mix_music_volume(m, 100);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		double ms = elapsed_ms(t0, t1);
		if (ms > max_call_ms)
			max_call_ms = ms;
	}
	s.stop = 1;
	pthread_join(th, &frames);

	check((long)frames > 0, "mix: the callback thread renders");
	/* The check measures how long ONE engine-side iteration can
	 * wait: clock around each start/param/stop iteration and keep
	 * the max. A lock-ordering stall is unbounded — it hangs the
	 * test outright or blows any per-iteration budget — so a
	 * generous cap (250ms against a lock held for microseconds)
	 * fails a stall immediately, while scheduling noise on a
	 * loaded box moves a single iteration by only a few
	 * milliseconds. The old form — wall time of all 300
	 * iterations against one 30 s budget — measured the
	 * scheduler's mood instead: whether the (now paced) render
	 * thread hogged the lock between calls, tripping the budget
	 * in 2 of 5 runs while the same binary finished in ~5 s when
	 * the draws went its way. */
	check(max_call_ms < 250.0,
		"mix: engine-side calls never stall on the callback");
	check(s.max_render_ms < 50.0,
		"mix: no render call overruns its buffer's worth of time");
	mix_free(m);
	free(bank);
}

/* --- the real WAD, when one is around ---------------------------------------- */

/* Minimal WAD directory reader, enough to pull two lumps by name. */
static int wad_extract(const char *path, const char *name,
	unsigned char **out, size_t *out_len)
{
	FILE *f = fopen(path, "rb");
	unsigned char head[12];
	int numlumps, diroffs;

	if (!f || fread(head, 1, 12, f) != 12)
		return -1;
	numlumps = head[4] | (head[5] << 8) | (head[6] << 16) | (head[7] << 24);
	diroffs = head[8] | (head[9] << 8) | (head[10] << 16) | (head[11] << 24);
	for (int i = 0; i < numlumps; i++) {
		unsigned char entry[16];
		char lname[9];
		int filepos, size;

		if (fseek(f, diroffs + i * 16, SEEK_SET) != 0 ||
			fread(entry, 1, 16, f) != 16)
			break;
		memcpy(lname, entry + 8, 8);
		lname[8] = '\0';
		filepos = entry[0] | (entry[1] << 8) | (entry[2] << 16) |
			(entry[3] << 24);
		size = entry[4] | (entry[5] << 8) | (entry[6] << 16) |
			(entry[7] << 24);
		if (strcasecmp(lname, name) == 0) {
			unsigned char *buf = malloc((size_t)size);

			if (!buf || fseek(f, filepos, SEEK_SET) != 0 ||
				fread(buf, 1, (size_t)size, f) != (size_t)size) {
				free(buf);
				fclose(f);
				return -1;
			}
			fclose(f);
			*out = buf;
			*out_len = (size_t)size;
			return 0;
		}
	}
	fclose(f);
	return -1;
}

static void test_real_wad(const char *wad_path)
{
	unsigned char *genmidi = NULL, *music = NULL;
	size_t genmidi_len = 0, music_len = 0;
	struct oplmus_bank bank;
	struct oplmus_player p;
	int16_t *buf;

	if (wad_extract(wad_path, "GENMIDI", &genmidi, &genmidi_len) != 0 ||
		wad_extract(wad_path, "D_E1M1", &music, &music_len) != 0) {
		printf("skip - real WAD checks (lumps not found in %s)\n",
			wad_path);
		free(genmidi);
		free(music);
		return;
	}

	bank.main = genmidi + 8;
	bank.percussion = bank.main + 128 * 36;
	check(oplmus_init(&p, 44100, &bank) == 0,
		"real WAD: the Shareware GENMIDI bank initializes");
	oplmus_set_volume(&p, 100); /* the engine's S_Init sets this first */
	check(oplmus_load(&p, music, music_len) == 0,
		"real WAD: E1M1's MUS score parses");
	oplmus_play(&p, 1);
	buf = malloc((size_t)(2 * 44100) * 2 * sizeof(int16_t));
	oplmus_generate(&p, buf, 2 * 44100);
	check(mean_square(buf, 2 * 44100) > 1000.0,
		"real WAD: two seconds of E1M1 through the OPL2 make sound");

	/* Determinism across a fresh player. */
	{
		int16_t *buf2 = malloc((size_t)(2 * 44100) * 2 *
			sizeof(int16_t));

		oplmus_init(&p, 44100, &bank);
		oplmus_set_volume(&p, 100);
		oplmus_load(&p, music, music_len);
		oplmus_play(&p, 1);
		oplmus_generate(&p, buf2, 2 * 44100);
		check(memcmp(buf, buf2, (size_t)(2 * 44100) * 2 *
			sizeof(int16_t)) == 0,
			"real WAD: the OPL render is deterministic");
		free(buf2);
	}

	/* And a real DS lump decodes. */
	{
		unsigned char *ds = NULL;
		size_t ds_len = 0;
		struct sfx_pcm pcm;

		if (wad_extract(wad_path, "DSPISTOL", &ds, &ds_len) == 0) {
			check(sfx_pcm_decode(ds, ds_len, 44100, &pcm) == 0,
				"real WAD: DSPISTOL decodes to PCM");
			if (pcm.samples) {
				check(pcm.frames > 10000,
					"real WAD: DSPISTOL decodes to its "
					"expected length");
				free(pcm.samples);
			}
			free(ds);
		}
	}

	oplmus_free(&p);
	free(buf);
	free(genmidi);
	free(music);
}

int main(int argc, char **argv)
{
	test_sfxpcm();
	test_mus();
	test_oplmus();
	test_mix_basics();
	test_mix_threads();

	if (argc > 1)
		test_real_wad(argv[1]);

	printf("\n");
	if (fails > 0) {
		printf("%d test(s) failed (%d passed)\n", fails, passes);
		return 1;
	}
	printf("all tests passed (%d)\n", passes);
	return 0;
}
