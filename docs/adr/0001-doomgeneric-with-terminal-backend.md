# doomgeneric with a custom terminal backend

We want the real Doom engine, but full ports (Chocolate Doom, PrBoom) drag in SDL and hundreds of platform-coupled features. We chose **doomgeneric**, a stripped vanilla-Doom port that reduces the platform layer to four functions (draw frame, poll keys, sleep, get time), and implement those against raw terminal I/O: ANSI truecolor half-blocks for video, termios raw mode for input, miniaudio for SFX, Nuked-OPL3 for music. A from-scratch raycaster was rejected because the user explicitly wants the authentic engine (enemy AI, weapons, level data all come from real Doom). SDL-based ports were rejected because the terminal backend needs zero system dependencies to survive a `curl | bash` install.

**Consequences**: vanilla-Doom fidelity (shareware WAD required, no multiplayer); terminal-specific limits (no mouse aiming, ~cell resolution) are accepted for v1.
