/* backend.c — the terminal backend, doomgeneric's porting layer.
 *
 * The DG_* contract below is the project's central seam (spec, Testing
 * Decisions): the engine calls these, and only these, to interact with the
 * outside world. Timers are already real (frame pacing arrives with topic
 * 03); video, input, and audio hooks are no-op stubs for now. Later tickets
 * replace one hook at a time without touching the engine:
 *
 *   topic 02  DG_DrawFrame      half-block renderer (framebuffer in → bytes out)
 *   topic 03  DG_GetKey         escape-sequence parser → engine key events
 *   topic 05  DG_Init           audio streams (SFX + OPL music)
 */

#include <stdint.h>
#include <time.h>

#include "doomgeneric.h"

void DG_Init(void)
{
}

void DG_DrawFrame(void)
{
}

int DG_GetKey(int *pressed, unsigned char *key)
{
	(void)pressed;
	(void)key;
	return 0; /* no key available */
}

void DG_SleepMs(uint32_t ms)
{
	struct timespec ts;
	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (long)(ms % 1000) * 1000000L;
	nanosleep(&ts, NULL);
}

uint32_t DG_GetTicksMs(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void DG_SetWindowTitle(const char *title)
{
	(void)title;
}
