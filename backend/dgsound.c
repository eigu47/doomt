/* dgsound.c — the engine's sound modules for the Terminal backend
 * (topic 05).
 *
 * With FEATURE_SOUND on, the engine looks up DG_sound_module (its
 * sfxdevice, SNDDEVICE_SB) and DG_music_module (music, always) in
 * i_sound.c — the SDL modules doomgeneric normally links are replaced
 * by ours:
 *
 *   - sound effects: the engine's DS lumps decoded to PCM (sfxpcm.c)
 *     and played on the mixer's channels (mix.c), the way
 *     chocolate-doom's i_sdlsound.c does it minus SDL: the same lump
 *     caching, channel bookkeeping and volume/panning split.
 *   - music: the WAD's GENMIDI bank handed to the OPL player
 *     (oplmus.c), which renders MUS scores through Nuked-OPL3 into
 *     the same mixer stream.
 *
 * The audio device (audio.c) is opened when the engine initializes
 * sound, on miniaudio's own callback thread; failure to open simply
 * degrades the game to silence.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "i_sound.h" /* FEATURE_SOUND: DG_sound_module/DG_music_module */
#include "w_wad.h"
#include "z_zone.h" /* PU_STATIC: lumps cached in the engine's zone */

#include "audio.h"
#include "mix.h"
/* The GENMIDI bank type and layout come from the player header
 * directly: the engine sound glue is its remaining consumer, per the
 * deepening spec (Ticket 3).
 */
#include "oplmus.h"
#include "sfxpcm.h"

/* Referenced by the engine's sound-variable binding when
 * FEATURE_SOUND is on; the decoder has its own conversion, so the
 * libsamplerate options are honored as variables but unused.
 */
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

/* The GENMIDI layout lives with the OPL player (oplmus.h), which owns
 * the bank format.
 */
#define GENMIDI_BANK_SIZE OPLMUS_GENMIDI_BANK_SIZE

/* A decoded sound effect, cached on the engine's sfxinfo. */
struct cached_sfx {
	int16_t *pcm;
	size_t frames;
};

/* --- Sound effects ---------------------------------------------------------- */

static boolean sound_initialized;
static boolean use_sfx_prefix;
static sfxinfo_t *channels_playing[MIX_SFX_CHANNELS];

/* The audio stream is built once, at the engine's own sample rate
 * (snd_samplerate); the device is opened on top of it. NULL until a
 * module builds it — the handle doubles as the "mixer up" fact
 * (deepening spec, Ticket 3).
 */
static mix *mixer;
static struct audio_device audio_dev;

/* chocolate-doom's GetSfxLumpName: linked sfx follow their link; Doom
 * prefixes lumps with DS.
 */
static void get_sfx_lump_name(sfxinfo_t *sfx, char *buf, size_t buf_len)
{
	if (sfx->link != NULL)
		sfx = sfx->link;

	if (use_sfx_prefix)
		snprintf(buf, buf_len, "ds%s", sfx->name);
	else
		snprintf(buf, buf_len, "%s", sfx->name);
}

static int get_sfx_lump_num(sfxinfo_t *sfxinfo)
{
	char namebuf[9];

	get_sfx_lump_name(sfxinfo, namebuf, sizeof(namebuf));
	return W_GetNumForName(namebuf);
}

/* Load and decode a sound effect into the sfxinfo's cache slot.
 * An undecodable lump leaves the cache empty and the sound silently
 * unplayable (the engine's own invalid-lump behavior).
 */
static boolean cache_sfx(sfxinfo_t *sfxinfo)
{
	struct cached_sfx *cached;
	const unsigned char *lump;
	struct sfx_pcm pcm;

	if (sfxinfo->driver_data != NULL)
		return true;

	cached = malloc(sizeof(*cached));
	if (!cached)
		return false;

	lump = (const unsigned char *)W_CacheLumpNum(sfxinfo->lumpnum,
		PU_STATIC);
	if (sfx_pcm_decode(lump, (size_t)W_LumpLength(sfxinfo->lumpnum),
		snd_samplerate, &pcm) != 0) {
		free(cached);
		return false;
	}

	cached->pcm = pcm.samples;
	cached->frames = pcm.frames;
	sfxinfo->driver_data = cached;
	return true;
}

static boolean sfx_init(boolean _use_sfx_prefix)
{
	use_sfx_prefix = _use_sfx_prefix;
	memset(channels_playing, 0, sizeof(channels_playing));

	mixer = mix_new(snd_samplerate, NULL);
	if (!mixer)
		return false;

	/* No device is not an error: the game runs silent. */
	audio_open(&audio_dev, snd_samplerate, mixer);

	sound_initialized = true;
	return true;
}

static void sfx_shutdown(void)
{
	if (!sound_initialized)
		return;

	sound_initialized = false;
	audio_close(&audio_dev);
	mix_free(mixer);
	mixer = NULL;
}

static int sfx_start(sfxinfo_t *sfxinfo, int channel, int vol, int sep)
{
	struct cached_sfx *cached;

	if (!sound_initialized || channel < 0 || channel >= MIX_SFX_CHANNELS)
		return -1;

	/* A new sound on a channel releases the old one. */
	mix_stop_sfx(mixer, channel);
	channels_playing[channel] = NULL;

	if (!cache_sfx(sfxinfo))
		return -1;
	cached = sfxinfo->driver_data;

	mix_start_sfx(mixer, channel, cached->pcm, cached->frames, vol, sep);
	channels_playing[channel] = sfxinfo;
	return channel;
}

static void sfx_stop(int channel)
{
	if (!sound_initialized || channel < 0 || channel >= MIX_SFX_CHANNELS)
		return;

	mix_stop_sfx(mixer, channel);
	channels_playing[channel] = NULL;
}

static boolean sfx_is_playing(int channel)
{
	if (!sound_initialized || channel < 0 || channel >= MIX_SFX_CHANNELS)
		return false;

	return mix_sfx_playing(mixer, channel);
}

static void sfx_update_params(int channel, int vol, int sep)
{
	if (!sound_initialized || channel < 0 || channel >= MIX_SFX_CHANNELS)
		return;

	mix_params_sfx(mixer, channel, vol, sep);
}

/* Periodic tick: channels whose sound finished release their slot. */
static void sfx_update(void)
{
	if (!sound_initialized)
		return;

	for (int i = 0; i < MIX_SFX_CHANNELS; i++) {
		if (channels_playing[i] != NULL && !sfx_is_playing(i))
			channels_playing[i] = NULL;
	}
}

static void sfx_cache_sounds(sfxinfo_t *sounds, int num_sounds)
{
	/* Sounds decode lazily on first play; nothing to precache. */
	(void)sounds;
	(void)num_sounds;
}

/* The engine's sfxdevice list: our module serves the card Doom
 * defaults to (and the other digital cards it can name).
 */
static snddevice_t sfx_devices[] = {
	SNDDEVICE_SB,
	SNDDEVICE_PAS,
	SNDDEVICE_GUS,
	SNDDEVICE_WAVEBLASTER,
	SNDDEVICE_SOUNDCANVAS,
	SNDDEVICE_AWE32,
};

sound_module_t DG_sound_module = {
	sfx_devices,
	sizeof(sfx_devices) / sizeof(*sfx_devices),
	sfx_init,
	sfx_shutdown,
	get_sfx_lump_num,
	sfx_update,
	sfx_update_params,
	sfx_start,
	sfx_stop,
	sfx_is_playing,
	sfx_cache_sounds,
};

/* --- Music ------------------------------------------------------------------ */

/* The GENMIDI lump is the DMX OPL instrument bank the WAD carries;
 * it outlives the music module (PU_STATIC in the engine's zone).
 */
static const unsigned char *genmidi_lump;
static struct oplmus_bank genmidi_bank;
static boolean music_initialized;

static boolean music_init(void)
{
	int lumpnum;
	const unsigned char *lump;

	/* The bank is read once; the WAD is loaded by the time the
	 * engine initializes music. */
	if (genmidi_lump != NULL)
		return true;
	lumpnum = W_CheckNumForName("genmidi");
	if (lumpnum < 0)
		return false;
	lump = (const unsigned char *)W_CacheLumpNum(lumpnum, PU_STATIC);

	/* The bank needs the header and the instrument records; be exact
	 * about it rather than synthesize noise. */
	if ((size_t)W_LumpLength(lumpnum) < GENMIDI_BANK_SIZE) {
		fprintf(stderr, "doomt: the WAD's GENMIDI lump is too small\n");
		return false;
	}
	if (memcmp(lump, "#OPL_II#", OPLMUS_GENMIDI_HEADER_LEN) != 0) {
		fprintf(stderr, "doomt: the WAD's GENMIDI lump is unrecognized\n");
		return false;
	}

	genmidi_lump = lump;
	genmidi_bank.main = lump + OPLMUS_GENMIDI_HEADER_LEN;
	genmidi_bank.percussion = genmidi_bank.main +
		OPLMUS_GENMIDI_NUM_INSTRS * OPLMUS_GENMIDI_INSTR_SIZE;

	/* The mixer already exists (sound effects initialize first),
	 * but when sound effects are disabled (-nosfx / no device) the
	 * music module initializes alone.
	 */
	if (!mixer) {
		mixer = mix_new(snd_samplerate, &genmidi_bank);
		if (!mixer)
			return false;
		audio_open(&audio_dev, snd_samplerate, mixer);
	} else {
		mix_music_bank(mixer, &genmidi_bank);
	}

	music_initialized = true;
	return true;
}

static void music_shutdown(void)
{
	if (!music_initialized)
		return;

	music_initialized = false;
	if (mixer && !sound_initialized) {
		/* Music alone owns the mixer (sound effects are off):
		 * tear it down with the device. When both modules ran,
		 * sfx_shutdown already closed everything. */
		audio_close(&audio_dev);
		mix_free(mixer);
		mixer = NULL;
	} else if (mixer) {
		mix_music_stop(mixer);
	}
}

static void *music_register(void *data, int len)
{
	if (!music_initialized)
		return NULL;

	if (mix_music_load(mixer, (const unsigned char *)data,
		(size_t)len) != 0) {
		fprintf(stderr,
			"doomt: music lump is not a MUS score; no music\n");
		return NULL;
	}
	return mixer;
}

static void music_unregister(void *handle)
{
	(void)handle;
	if (!music_initialized)
		return;
	mix_music_stop(mixer);
}

static void music_play(void *handle, boolean looping)
{
	(void)handle;
	if (!music_initialized)
		return;
	mix_music_play(mixer, looping ? 1 : 0);
}

static void music_stop(void)
{
	if (!music_initialized)
		return;
	mix_music_stop(mixer);
}

static void music_pause(void)
{
	if (!music_initialized)
		return;
	mix_music_pause(mixer);
}

static void music_resume(void)
{
	if (!music_initialized)
		return;
	mix_music_resume(mixer);
}

static void music_set_volume(int volume)
{
	if (!music_initialized)
		return;
	mix_music_volume(mixer, volume);
}

static boolean music_is_playing(void)
{
	if (!music_initialized)
		return false;
	return mix_music_playing(mixer) ? true : false;
}

static snddevice_t music_devices[] = {
	SNDDEVICE_ADLIB,
	SNDDEVICE_SB,
};

music_module_t DG_music_module = {
	music_devices,
	sizeof(music_devices) / sizeof(*music_devices),
	music_init,
	music_shutdown,
	music_set_volume,
	music_pause,
	music_resume,
	music_register,
	music_unregister,
	music_play,
	music_stop,
	music_is_playing,
	NULL, /* Poll: the mixer's callback drives the score */
};
