# doomt — the real Doom engine, in your terminal.
#
# Build model (ADR-0001, ADR-0002): one flat pile of C. The doomgeneric
# engine is downloaded at build time (never vendored in this repo) and
# compiled together with the terminal backend by plain cc into a single
# self-contained binary. No configure step, no system libraries.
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

PROJECT := doomt
DOOMT_VERSION := 0.1.0

CC ?= cc

BUILD := build
OBJDIR := $(BUILD)/obj
TARDIR := $(BUILD)/engine
# Overridable so tests can exercise a failed engine download (Seam A)
# without disturbing the real fetched tree.
ENGINE_DIR ?= $(TARDIR)/doomgeneric-$(ENGINE_COMMIT)
ENGINE_STAMP := $(ENGINE_DIR)/.pinned
ENGINE_TARBALL := $(ENGINE_DIR).tar.gz

# Engine compile-time configuration (matches upstream's plain-Linux build).
CFLAGS += -Wall -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE

# Engine headers live next to the engine sources; our backend includes them.
CPPFLAGS += -I$(ENGINE_DIR)/doomgeneric

# Everything upstream except the platform ports (our backend is the port)
# plus the SDL/allegro sound modules — with FEATURE_SOUND off, the engine's
# dummy.c provides the sound stubs (topic 05 swaps in our DG sound/music
# modules). The list is explicit (as upstream's own Makefile is) so a fresh
# checkout needs no re-scan after the out-of-tree fetch.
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
	backend/input.c backend/term.c backend/loop.c backend/wad.c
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

.PHONY: all
# Two-phase: the engine must be fetched before the engine-object pattern
# rules can match (the files they need don't exist at parse time on a fresh
# checkout), so fetch first, then build in a second make invocation.
all:
	@$(MAKE) --no-print-directory fetch
	@$(MAKE) --no-print-directory $(PROJECT)

.PHONY: test
test:
	@$(MAKE) --no-print-directory all
	@$(MAKE) --no-print-directory $(VIDEOTEST) $(INPUTTEST) $(LOOPTEST) $(WADTEST)
	sh tests/run.sh

$(VIDEOTEST): tests/videotest.c backend/video.c backend/video.h | $(BUILD)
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

$(PROJECT): $(ENGINE_STAMP) $(BACKEND_OBJS) $(ENGINE_OBJS) | preflight
	@echo '[Linking $@]'
	@$(CC) $(BACKEND_OBJS) $(ENGINE_OBJS) -o $@

# The Engine pin makes the fetch reproducible: a fixed upstream commit via
# a source tarball, extracted out-of-tree under build/ (gitignored, so the
# engine never pollutes git status or the committed tree).
.PHONY: fetch
# preflight runs first so a missing compiler fails before any download.
fetch: preflight $(ENGINE_STAMP)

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
	rm -rf $(TARDIR)
