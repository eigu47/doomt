# doomt — the real Doom engine, in your terminal.
#
# Build model (ADR-0001, ADR-0002): one flat pile of C. The doomgeneric
# engine and the two single-file audio libraries (miniaudio, Nuked-OPL3)
# are downloaded at build time at fixed pins (never vendored in this
# repo) and compiled together with the terminal backend by plain cc
# into a single self-contained binary. No configure step, no system
# libraries.
#
# Usage:
#   make            fetch the engine at the pin and build ./doomt
#   make test       build, then run sh tests/run.sh
#   make clean      remove the binary and all build artifacts
#   make realclean  'clean' plus the downloaded engine
#
# Tests: sh tests/run.sh  (no terminal, WAD, or audio device needed)

# Engine pin: the fixed upstream ozkl/doomgeneric commit we always build
# against. Bumping this commit is the only route by which upstream engine
# changes can enter the build (never a floating branch).
# Upstream head as of 2026-10-11.
ENGINE_COMMIT := e257a09527062bfb986b6e5e0780839b6cbd5b71
ENGINE_URL ?= https://codeload.github.com/ozkl/doomgeneric/tar.gz/$(ENGINE_COMMIT)

# Third-party single-file audio libraries (topic 05), fetched at build
# time at fixed pins exactly like the engine, so every external byte in
# the binary is reproducible from a recorded source. The three fetch
# recipes below repeat the engine's curl/validate pattern on purpose:
# each library gets the same shape, so the next dependency copies the
# closest one rather than inventing an abstraction.
#   - miniaudio: the OS-audio library (MIT) that carries the sound
#   - Nuked-OPL3: the OPL chip emulator (LGPL-2.1; see ADR-0004) behind
#     the music
MINIAUDIO_COMMIT := 9634bedb5b5a2ca38c1ee7108a9358a4e233f14d
MINIAUDIO_URL ?= https://raw.githubusercontent.com/mackron/miniaudio/$(MINIAUDIO_COMMIT)
OPL3_COMMIT := 765ec962e473aeb767e4cba74ffdc8f588ffbfe8
OPL3_URL ?= https://codeload.github.com/nukeykt/Nuked-OPL3/tar.gz/$(OPL3_COMMIT)

PROJECT := doomt
DOOMT_VERSION := 0.1.0

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
# miniaudio on macOS needs the audio frameworks at link time.
LDLIBS := -framework CoreAudio -framework CoreFoundation \
	-framework AudioUnit -framework AudioToolbox -framework CoreServices \
	-lpthread
else
LDLIBS := -ldl -lpthread -lm
endif

CC ?= cc

BUILD := build
OBJDIR := $(BUILD)/obj
TARDIR := $(BUILD)/engine
DEPSDIR := $(BUILD)/deps
# Overridable so tests can exercise a failed engine download (Seam A)
# without disturbing the real fetched tree.
ENGINE_DIR ?= $(TARDIR)/doomgeneric-$(ENGINE_COMMIT)
ENGINE_STAMP := $(ENGINE_DIR)/.pinned
ENGINE_TARBALL := $(ENGINE_DIR).tar.gz
MINIAUDIO_DIR ?= $(DEPSDIR)/miniaudio
MINIAUDIO_STAMP := $(MINIAUDIO_DIR)/.pinned
OPL3_DIR ?= $(DEPSDIR)/opl3
OPL3_STAMP := $(OPL3_DIR)/.pinned
OPL3_TARBALL := $(OPL3_DIR).tar.gz

# Engine compile-time configuration (matches upstream's plain-Linux
# build). FEATURE_SOUND turns on the engine's sound path: our DG sound
# modules (backend/dgsound.c) take the place of the SDL ones upstream
# ships, and the engine's dummy.c sound stubs stay unused.
CFLAGS += -Wall -DFEATURE_SOUND -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE

# Engine headers live next to the engine sources; our backend includes them.
# backend/sdlshim satisfies the engine's SDL_mixer.h include with our
# modules in its place.
CPPFLAGS += -I$(ENGINE_DIR)/doomgeneric -Ibackend/sdlshim \
	-I$(MINIAUDIO_DIR) -I$(OPL3_DIR)

# Everything upstream except the platform ports (our backend is the port)
# and the SDL/allegro sound modules — with FEATURE_SOUND always on, the
# engine's own i_sound.c binds our DG sound/music modules (topic 05) and
# the dummy.c stubs compile but are never used. The list is explicit (as
# upstream's own Makefile is) so a fresh checkout needs no re-scan after
# the out-of-tree fetch.
ENGINE_SOURCES := \
	am_map.c \
	d_event.c \
	d_items.c \
	d_iwad.c \
	d_loop.c \
	d_main.c \
	d_mode.c \
	d_net.c \
	doomdef.c \
	doomgeneric.c \
	doomstat.c \
	dstrings.c \
	dummy.c \
	f_finale.c \
	f_wipe.c \
	g_game.c \
	gusconf.c \
	hu_lib.c \
	hu_stuff.c \
	i_cdmus.c \
	icon.c \
	i_endoom.c \
	i_input.c \
	i_joystick.c \
	info.c \
	i_scale.c \
	i_sound.c \
	i_system.c \
	i_timer.c \
	i_video.c \
	m_argv.c \
	m_bbox.c \
	m_cheat.c \
	m_config.c \
	m_controls.c \
	memio.c \
	m_fixed.c \
	m_menu.c \
	m_misc.c \
	m_random.c \
	mus2mid.c \
	p_ceilng.c \
	p_doors.c \
	p_enemy.c \
	p_floor.c \
	p_inter.c \
	p_lights.c \
	p_map.c \
	p_maputl.c \
	p_mobj.c \
	p_plats.c \
	p_pspr.c \
	p_saveg.c \
	p_setup.c \
	p_sight.c \
	p_spec.c \
	p_switch.c \
	p_telept.c \
	p_tick.c \
	p_user.c \
	r_bsp.c \
	r_data.c \
	r_draw.c \
	r_main.c \
	r_plane.c \
	r_segs.c \
	r_sky.c \
	r_things.c \
	sha1.c \
	sounds.c \
	s_sound.c \
	statdump.c \
	st_lib.c \
	st_stuff.c \
	tables.c \
	v_video.c \
	w_checksum.c \
	w_file.c \
	w_file_stdc.c \
	wi_stuff.c \
	w_main.c \
	w_wad.c \
	z_zone.c

ENGINE_OBJS := $(addprefix $(OBJDIR)/,$(ENGINE_SOURCES:.c=.o))

BACKEND_SRCS := backend/main.c backend/backend.c backend/video.c \
	backend/input.c backend/term.c backend/quit.c backend/loop.c \
	backend/wad.c backend/sfxpcm.c backend/mus.c backend/oplmus.c \
	backend/mix.c backend/audio.c backend/dgsound.c
BACKEND_OBJS := $(addprefix $(OBJDIR)/,$(notdir $(BACKEND_SRCS:.c=.o)))

# Seam 1 contract tests (Testing Decisions): the pure video module via
# tests/videotest.c (framebuffer in → byte stream out), the pure input
# parser via tests/inputtest.c (raw key bytes in → key events out), and
# the pacing loop via tests/looptest.c (fake clock in → frame times
# out). No terminal, clock, WAD, or audio device needed at run time;
# the engine headers are needed for the pixel/key types.
VIDEOTEST := $(BUILD)/videotest
INPUTTEST := $(BUILD)/inputtest
LOOPTEST := $(BUILD)/looptest
WADTEST := $(BUILD)/wadtest
AUDIOTEST := $(BUILD)/audiotest

.PHONY: all
# Two-phase: the engine and libraries must be fetched before the
# engine-object pattern rules can match (the files they need don't
# exist at parse time on a fresh checkout), so fetch first, then build
# in a second make invocation.
all:
	@$(MAKE) --no-print-directory fetch
	@$(MAKE) --no-print-directory $(PROJECT)

.PHONY: test
test:
	@$(MAKE) --no-print-directory all
	@$(MAKE) --no-print-directory $(VIDEOTEST) $(INPUTTEST) $(LOOPTEST) \
		$(WADTEST) $(AUDIOTEST)
	sh tests/run.sh

$(VIDEOTEST): tests/videotest.c backend/video.c backend/video.h \
	| $(BUILD)
	@echo '[Compiling $@]'
	@$(CC) $(CPPFLAGS) $(CFLAGS) -Ibackend tests/videotest.c backend/video.c -o $@

$(INPUTTEST): tests/inputtest.c backend/input.c backend/input.h | $(BUILD)
	@echo '[Compiling $@]'
	@$(CC) $(CPPFLAGS) $(CFLAGS) -Ibackend tests/inputtest.c backend/input.c -o $@

$(LOOPTEST): tests/looptest.c backend/loop.c backend/loop.h | $(BUILD)
	@echo '[Compiling $@]'
	@$(CC) $(CPPFLAGS) $(CFLAGS) -Ibackend tests/looptest.c backend/loop.c -o $@

$(WADTEST): tests/wadtest.c backend/wad.c backend/wad.h | $(BUILD)
	@echo '[Compiling $@]'
	@$(CC) $(CPPFLAGS) $(CFLAGS) -Ibackend tests/wadtest.c backend/wad.c -o $@

# The audio contract tests drive all four pure audio modules (SFX
# decode, MUS parse, OPL player, mixer); the OPL chip and the engine
# headers the SFX type uses come from the fetched pins.
$(AUDIOTEST): tests/audiotest.c backend/sfxpcm.c backend/mus.c \
	backend/oplmus.c backend/mix.c backend/sfxpcm.h backend/mus.h \
	backend/oplmus.h backend/mix.h | $(BUILD) $(OPL3_STAMP) $(ENGINE_STAMP)
	@echo '[Compiling $@]'
	@$(CC) $(CPPFLAGS) $(CFLAGS) -Ibackend tests/audiotest.c \
		backend/sfxpcm.c backend/mus.c backend/oplmus.c backend/mix.c \
		$(OPL3_DIR)/opl3.c -o $@

# The two fetched single-file libraries compile straight into the
# binary. (These rules sit below `all` on purpose: the first target in
# the file is make's default goal, and it must stay `all`.)
$(OBJDIR)/opl3.o: $(OPL3_DIR)/opl3.c | $(OBJDIR) $(OPL3_STAMP)
	@echo '[Compiling $<]'
	@$(CC) $(CFLAGS) -c $< -o $@

# miniaudio is a single header; the implementation is one more TU
# compiled from the header itself.
$(OBJDIR)/miniaudio.o: $(MINIAUDIO_DIR)/miniaudio.h | $(OBJDIR) \
	$(MINIAUDIO_STAMP)
	@echo '[Compiling $<]'
	@$(CC) -x c $(CFLAGS) -DMINIAUDIO_IMPLEMENTATION \
		-I$(MINIAUDIO_DIR) -c $< -o $@

DEP_OBJS := $(OBJDIR)/opl3.o $(OBJDIR)/miniaudio.o

$(PROJECT): $(ENGINE_STAMP) $(BACKEND_OBJS) $(ENGINE_OBJS) $(DEP_OBJS) | preflight
	@echo '[Linking $@]'
	@$(CC) $(BACKEND_OBJS) $(ENGINE_OBJS) $(DEP_OBJS) -o $@ $(LDLIBS)

# The Engine pin makes the fetch reproducible: a fixed upstream commit via
# a source tarball, extracted out-of-tree under build/ (gitignored, so the
# engine never pollutes git status or the committed tree).
.PHONY: fetch
# preflight runs first so a missing compiler fails before any download.
fetch: preflight $(ENGINE_STAMP) $(MINIAUDIO_STAMP) $(OPL3_STAMP)

$(OPL3_STAMP): | $(DEPSDIR)
	@mkdir -p $(OPL3_DIR)
	@echo "$(PROJECT): downloading Nuked-OPL3, pinned to commit $(OPL3_COMMIT)"
	@curl -fsSL --retry 2 -o $(OPL3_TARBALL) $(OPL3_URL) || { \
		echo "$(PROJECT): could not download the OPL emulator (pin $(OPL3_COMMIT)) from:" >&2; \
		echo "$(PROJECT):   $(OPL3_URL)" >&2; \
		echo "$(PROJECT): check your network connection, then re-run make." >&2; \
		exit 1; \
	}
	tar -xzf $(OPL3_TARBALL) -C $(OPL3_DIR) --strip-components=1 \
		|| { echo "$(PROJECT): failed to extract the OPL emulator tarball." >&2; exit 1; }
	@test -f $(OPL3_DIR)/opl3.c || { \
		echo "$(PROJECT): the downloaded OPL emulator is missing its sources." >&2; exit 1; }
	@touch $@

$(MINIAUDIO_STAMP): | $(DEPSDIR)
	@mkdir -p $(MINIAUDIO_DIR)
	@echo "$(PROJECT): downloading miniaudio, pinned to commit $(MINIAUDIO_COMMIT)"
	@curl -fsSL --retry 2 -o $(MINIAUDIO_DIR)/miniaudio.h \
		$(MINIAUDIO_URL)/miniaudio.h || { \
		echo "$(PROJECT): could not download miniaudio (pin $(MINIAUDIO_COMMIT)) from:" >&2; \
		echo "$(PROJECT):   $(MINIAUDIO_URL)/miniaudio.h" >&2; \
		echo "$(PROJECT): check your network connection, then re-run make." >&2; \
		exit 1; \
	}
	# The license file is a courtesy copy; the pinned header itself
	# is the hard requirement, so a LICENSE download failure is
	# tolerated here (every other fetch step fails loudly).
	@curl -fsSL --retry 2 -o $(MINIAUDIO_DIR)/LICENSE \
		$(MINIAUDIO_URL)/LICENSE || true
	@test -s $(MINIAUDIO_DIR)/miniaudio.h || { \
		echo "$(PROJECT): the downloaded miniaudio header is empty." >&2; exit 1; }
	@touch $@

$(ENGINE_STAMP): | $(TARDIR)
	@command -v curl >/dev/null 2>&1 || { \
		echo "$(PROJECT): curl is required to download the Doom engine." >&2; \
		echo "$(PROJECT): install curl and re-run make." >&2; \
		exit 1; \
	}
	@echo "$(PROJECT): downloading doomgeneric engine, pinned to commit $(ENGINE_COMMIT)"
	@curl -fsSL --retry 2 -o $(ENGINE_TARBALL) $(ENGINE_URL) || { \
		echo "$(PROJECT): could not download the Doom engine (pin $(ENGINE_COMMIT)) from:" >&2; \
		echo "$(PROJECT):   $(ENGINE_URL)" >&2; \
		echo "$(PROJECT): check your network connection, then re-run make." >&2; \
		exit 1; \
	}
	@mkdir -p $(ENGINE_DIR)
	tar -xzf $(ENGINE_TARBALL) -C $(ENGINE_DIR) --strip-components=1 \
		|| { echo "$(PROJECT): failed to extract the downloaded engine tarball." >&2; exit 1; }
	@touch $@

$(TARDIR):
	mkdir -p $(TARDIR)

$(DEPSDIR):
	mkdir -p $(DEPSDIR)

.PHONY: preflight
preflight:
	@command -v $(CC) >/dev/null 2>&1 || { \
		echo "$(PROJECT): no C compiler '$(CC)' found on PATH." >&2; \
		echo "$(PROJECT): install a C compiler (e.g. 'apt install build-essential' or 'xcode-select --install') and re-run make." >&2; \
		exit 1; \
	}

# Backend compile defines: version and engine pin come from the Makefile only.
$(OBJDIR)/%.o: backend/%.c | $(OBJDIR) $(ENGINE_STAMP)
	@echo '[Compiling $<]'
	@$(CC) $(CPPFLAGS) $(CFLAGS) -DDOOMT_VERSION='"$(DOOMT_VERSION)"' -DENGINE_PIN='"$(ENGINE_COMMIT)"' -c $< -o $@

$(OBJDIR)/%.o: $(ENGINE_DIR)/doomgeneric/%.c | $(OBJDIR) $(ENGINE_STAMP)
	@echo '[Compiling $<]'
	@$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OBJDIR):
	mkdir -p $(OBJDIR)

$(BUILD):
	mkdir -p $(BUILD)

.PHONY: clean
clean:
	rm -rf $(OBJDIR)
	rm -f $(PROJECT)

.PHONY: realclean
realclean: clean
	rm -rf $(TARDIR) $(DEPSDIR)
