# 06: Distribution — CI prebuilts, installer, README

**What to build:** The distribution half — the project's novel contribution. A git tag triggers CI that builds Prebuilt binaries (Linux x86_64, Linux aarch64, macOS) running both test seams on each platform, and attaches them to a GitHub Release. The installer one-liner (`curl | bash`) then: fetches the Prebuilt for the user's OS/arch — falling back to a Source fallback build at the Engine pin when no Prebuilt matches or the download fails — downloads the Shareware WAD to the user data directory, installs the `doomt` binary to the user's bin directory, and launches the game. Idempotent, no sudo, no package-manager calls; explains what it downloads before doing it. README carries the one-liner, platforms, controls, and GPL-2.0.

**Blocked by:** 02 (Video), 04 (WAD acquisition), 05 (Audio) — the feature-complete binary.

**Status:** ready-for-agent

- [ ] Tagging a release produces Prebuilts for Linux x86_64, Linux aarch64, and macOS, each having passed the DG-contract and pty smoke tests on its platform
- [ ] On a clean machine, `curl | bash` installs and launches the game end-to-end (verified in a fresh container)
- [ ] No matching Prebuilt → Source fallback path: engine fetched at the Engine pin, compiled, installed, plays
- [ ] Installer is idempotent: re-running repairs without duplicating or breaking
- [ ] Shareware WAD auto-downloaded once to the user data directory; re-runs reuse it
- [ ] Every download/install step is announced up front; failures produce the spec's precise error messages
- [ ] README: one-liner first, supported platforms (WSL documented for Windows), controls table, GPL-2.0 license file, WAD provenance note
