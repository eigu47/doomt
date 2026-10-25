/* The engine's i_sound.c includes <SDL_mixer.h> when FEATURE_SOUND is
 * on, but doomgeneric's SDL sound modules (which actually use it) are
 * not part of this build: our DG sound modules (dgsound.c) replace
 * them. The header is a shim that satisfies the include and nothing
 * more — see ADR-0004.
 */
