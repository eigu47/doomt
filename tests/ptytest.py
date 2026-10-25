# ptytest.py — the pty end-to-end smoke (the spec's second named seam).
# The real doomt binary runs attached to a pseudo-terminal; a scripted
# key stream goes in and the suite asserts:
#
#   - the controls screen shows at first launch (and only then)
#   - the WAD is found by itself: a set DOOMWADDIR wins (story 10),
#     else the data dir the installer fills (ticket 04)
#   - a missing WAD is doomt's own precise error, before the terminal
#     is touched
#   - frames are produced while the game runs
#   - input changes what's on screen (holding W moves the view)
#   - the game exits cleanly (menu quit, and Ctrl-C) with the terminal
#     fully restored (cursor shown, alternate screen left, keyboard
#     protocol popped)
#
# Needs a WAD (the Shareware WAD): pass its directory as DOOMWADDIR or
# place doom1.wad in ~/.local/share/doomt/. Without one, the no-WAD
# flow still runs (controls screen + doomt's missing-WAD error) and
# the playable checks are skipped with a note.
#
# Run directly (python3 tests/ptytest.py) or via make test.
# Exit code 0 = pass, 1 = failure.

import os, pty, sys, time, select, subprocess, struct, shutil, termios, fcntl, tempfile

BINARY = os.path.join(os.path.dirname(__file__), "..", "doomt")
COLS, ROWS = 80, 24

# The XTGETTCAP probe (tickets 07/08): what doomt sends and what a
# truecolor terminal answers (RGB=8, bits per channel, hex-encoded;
# Co=256, the color count; Tc=1, the boolean spelling). A scripted
# terminal can play that side and doomt must upgrade to half-blocks.
PROBE_QUERY = b"\033P+q524742;436f;5463\033\\"
PROBE_REPLY = b"\033P1+r524742=38;436f=323536;5463=31\033\\"

passes = 0
fails = 0
skips = 0

def ok(name):
    global passes
    passes += 1
    print("ok - %s" % name)

def bad(name):
    global fails
    fails += 1
    print("not ok - %s" % name)

def skip(name):
    global skips
    skips += 1
    print("skip - %s" % name)

def check(cond, name):
    if cond:
        ok(name)
    else:
        bad(name)

class Game:
    """doomt attached to a pty, driven by timed byte bursts."""

    def __init__(self, args=None, data_home=None, doomwaddir=None,
                 extra_env=None, answer_probe=False):
        env = dict(os.environ)
        if data_home is not None:
            env["HOME"] = data_home
        # The WAD stages under test are exactly what we say they are.
        if doomwaddir is not None:
            env["DOOMWADDIR"] = doomwaddir
        else:
            env.pop("DOOMWADDIR", None)
        env.setdefault("TERM", "xterm-256color")
        env.setdefault("COLORTERM", "truecolor")
        env.setdefault("LANG", "C.UTF-8")
        # tmux leaks into the detection (a real TMUX would send the
        # probe down the tmux-CLI path against the real server); tests
        # that want it set it deliberately.
        env.pop("TMUX", None)
        if extra_env:
            env.update(extra_env)
        self.answer_probe = answer_probe
        self.replied = False
        self.master, slave = pty.openpty()
        # a fixed window size so the rendered geometry is predictable
        fcntl.ioctl(slave, termios.TIOCSWINSZ,
                    struct.pack("HHHH", ROWS, COLS, 0, 0))
        self.proc = subprocess.Popen([BINARY] + (args or []), stdin=slave,
            stdout=slave, stderr=slave, env=env, close_fds=True)
        os.close(slave)
        self.out = b""

    def pump(self, seconds):
        deadline = time.time() + seconds
        while time.time() < deadline:
            r, _, _ = select.select([self.master], [], [], 0.02)
            if r:
                try:
                    data = os.read(self.master, 65536)
                except OSError:
                    break
                if not data:
                    break
                self.out += data
                if self.answer_probe and not self.replied and \
                        PROBE_QUERY in self.out:
                    # The scripted terminal answers the truecolor
                    # query the way xterm/foot/kitty do.
                    os.write(self.master, PROBE_REPLY)
                    self.replied = True

    def send(self, burst, pause=0.4):
        """Send one key burst, then read `pace` seconds of output."""
        os.write(self.master, burst)
        self.pump(pause)

    def wait_exit(self, timeout=10.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            self.pump(0.1)
            if self.proc.poll() is not None:
                self.pump(0.2)
                return True
        return False

    def kill(self):
        if self.proc.poll() is None:
            self.proc.kill()
        self.proc.wait()
        try:
            os.close(self.master)
        except OSError:
            pass

def find_wad():
    d = os.environ.get("DOOMWADDIR")
    if d and os.path.exists(os.path.join(d, "doom1.wad")):
        return os.path.join(d, "doom1.wad")
    home = os.path.expanduser("~")
    p = os.path.join(home, ".local/share/doomt/doom1.wad")
    return p if os.path.exists(p) else None

def picture_changed(before, after):
    """Different final-frame content means the game state moved."""
    return len(before) > 0 and len(after) > 0 and before != after

def start_game(g):
    """From the title screen: Enter accepts the menu, picks new game,
    episode 1 and skill 1, and lands in a game."""
    for _ in range(4):
        g.send(b"\r", 1.0)

def menu_open(g):
    """Press Escape and make sure the menu actually opened: the screen
    changes when the menu opens, so a press that got lost (or a menu
    that was already open) is corrected with a second press."""
    before = g.out[-2000:]
    g.send(b"\033", 0.6)
    if picture_changed(before, g.out[-2000:]):
        return
    # Nothing changed: the key was lost, or the menu was open and
    # just got closed. Either way, one more press opens it.
    g.send(b"\033", 0.6)

def quit_via_menu(g):
    """Esc opens the menu; walk down to Quit, confirm. Under load the
    key bursts can land between frames, so the menu-open step
    self-corrects and one full retry is allowed."""
    for attempt in range(2):
        menu_open(g)
        g.send(b"\x1b[B" * 5, 0.8)
        g.send(b"\r", 1.0)
        g.send(b"y", 2.0)
        if g.wait_exit():
            return True
        g.pump(1.5)  # let lagged frames settle before retrying
    return False

def check_teardown(game):
    """The terminal must be fully restored, with nothing after."""
    for marker in (b"\033[<u", b"\033[?25h", b"\033[?1049l"):
        check(marker in game.out, "teardown restores (%s)" % marker.decode("ascii"))
    tail = game.out[game.out.rfind(b"\033[?1049l") + 8:]
    check(len(tail) < 4, "no output after teardown")

def test_no_wad_flow():
    """The missing-WAD path (ticket 04): doomt's own precise error in
    cooked mode — nothing found, nonzero exit, terminal untouched."""
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    g = Game(data_home=home)
    g.pump(1.5)
    check(b"Press Enter to play" in g.out,
        "first launch shows the controls screen")
    g.send(b"\n", 2.0)
    marker = os.path.join(home, ".local/share/doomt/controls-shown")
    check(os.path.exists(marker),
        "the controls screen leaves its first-launch marker")
    exited = g.wait_exit(10.0)
    check(exited, "a missing WAD still exits (no hang, no kill needed)")
    if exited:
        check(g.proc.poll() != 0, "the missing-WAD error is reported nonzero")
    check(b"no WAD file found" in g.out,
        "the missing-WAD error is doomt's own message")
    check(b"DOOMWADDIR" in g.out,
        "the missing-WAD error names where it looked and the fix")
    check(b"\033[?1049h" not in g.out,
        "the missing-WAD path never touches the terminal state")
    g.kill()

    # Second launch with the same data home: no controls screen again.
    g2 = Game(data_home=home)
    g2.pump(1.5)
    check(b"Press Enter to play" not in g2.out,
        "second launch skips the controls screen")
    g2.kill()

def test_playable_flow(wad):
    """Title -> start a game -> move -> quit through the menu. The WAD
    is supplied the way a Doom owner does: a set DOOMWADDIR (story 10)."""
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    g = Game(data_home=home, doomwaddir=os.path.dirname(wad))
    try:
        g.pump(1.5)
        check(b"Press Enter to play" in g.out,
            "playable flow: controls screen shows on a fresh home")
        g.send(b"\n", 2.0)  # dismiss controls
        frames_before = len(g.out)
        g.pump(1.5)
        check(len(g.out) > frames_before + 1000,
            "playable flow: the title screen renders frames")
        title_tail = g.out[-4000:]

        start_game(g)
        check(picture_changed(title_tail, g.out[-4000:]),
            "playable flow: menus and game change the picture")

        # Hold W via a repeated keystroke stream (real terminals
        # auto-repeat): the view must move.
        before = g.out[-4000:]
        for _ in range(10):
            os.write(g.master, b"w")
            time.sleep(0.03)
        g.pump(1.5)
        check(picture_changed(before, g.out[-4000:]),
            "playable flow: holding W changes the view")

        check(quit_via_menu(g), "playable flow: menu quit exits cleanly")
        if g.proc.poll() is not None:
            check(g.proc.poll() == 0, "playable flow: exit code 0")
        check_teardown(g)
    finally:
        g.kill()

def test_data_dir_flow(wad):
    """The data-dir stage (ticket 04): the WAD the installer downloads
    is found with no DOOMWADDIR and no -iwad."""
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    datadir = os.path.join(home, ".local/share/doomt")
    os.makedirs(datadir, exist_ok=True)
    shutil.copy(wad, os.path.join(datadir, "doom1.wad"))
    g = Game(data_home=home)
    try:
        g.pump(1.5)
        g.send(b"\n", 2.0)
        frames_before = len(g.out)
        g.pump(1.5)
        check(len(g.out) > frames_before + 1000,
            "data-dir flow: the shareware WAD is found and the game runs")
        check(b"no WAD file found" not in g.out,
            "data-dir flow: no missing-WAD error")
        g.send(b"\003", 2.0)  # Ctrl-C out
        check(g.wait_exit(), "data-dir flow: exits cleanly")
    finally:
        g.kill()

def test_ctrl_c_flow(wad):
    """Ctrl-C mid-game exits cleanly with the terminal restored."""
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    g = Game(data_home=home, doomwaddir=os.path.dirname(wad))
    try:
        g.pump(1.5)
        g.send(b"\n", 2.0)
        start_game(g)
        g.send(b"\003", 2.0)  # Ctrl-C
        check(g.wait_exit(), "Ctrl-C exits cleanly")
        check(b"\033[?1049l" in g.out and b"\033[?25h" in g.out,
            "Ctrl-C teardown restores the terminal")
    finally:
        g.kill()

def test_probe_detection_flow(wad):
    """Tickets 07/08: the detection ladder. When the environment stays
    silent about truecolor (no COLORTERM — tmux's panes, unforwarded
    SSH), doomt steps down the ladder: 256 colors from TERM when it
    says so, otherwise it asks (XTGETTCAP or tmux) and upgrades on a
    positive answer."""
    # (a) A terminal that answers XTGETTCAP the way xterm, foot,
    # kitty, ghostty and wezterm do gets truecolor — even from an env
    # that only claimed the 256 tier.
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    g = Game(data_home=home, doomwaddir=os.path.dirname(wad),
             extra_env={"COLORTERM": ""}, answer_probe=True)
    try:
        g.pump(1.5)
        g.send(b"\n", 3.5)
        check(PROBE_QUERY in g.out, "probe: the XTGETTCAP query is sent")
        check(b"38;2;" in g.out,
            "probe: a truecolor reply upgrades the 256 tier to half-blocks")
        g.send(b"\003", 2.0)
        check(g.wait_exit(), "probe: exits cleanly after the probe")
    finally:
        g.kill()

    # (b) A 256color TERM lights the middle tier straight from the
    # environment; the probe still runs once hoping for a truecolor
    # upgrade, and silence leaves the tier standing.
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    g = Game(data_home=home, doomwaddir=os.path.dirname(wad),
             extra_env={"COLORTERM": ""})
    try:
        g.pump(1.5)
        g.send(b"\n", 3.5)
        check(PROBE_QUERY in g.out,
            "256 tier: the probe still asks after a truecolor upgrade")
        check(b"38;5;" in g.out,
            "256 tier: palette SGRs render the frame")
        check(b"38;2;" not in g.out,
            "256 tier: no truecolor escapes")
        g.send(b"\003", 2.0)
        check(g.wait_exit(), "256 tier: exits cleanly")
    finally:
        g.kill()

    # (c) A terminal with neither truecolor nor a 256color TERM: the
    # probe is sent, silence keeps the ASCII fallback.
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    g = Game(data_home=home, doomwaddir=os.path.dirname(wad),
             extra_env={"TERM": "vt100", "COLORTERM": ""})
    try:
        g.pump(1.5)
        g.send(b"\n", 3.5)
        check(PROBE_QUERY in g.out,
            "ascii: the XTGETTCAP query is sent")
        check(b"38;5;" not in g.out and b"38;2;" not in g.out,
            "ascii: an unanswered probe keeps the ASCII fallback")
        check(len(g.out) > 2000, "ascii: ASCII frames still render")
        g.send(b"\003", 2.0)
        check(g.wait_exit(), "ascii: exits cleanly after the probe")
    finally:
        g.kill()

    # (d) Inside tmux (TMUX set): no escape query reaches the outer
    # terminal; tmux's own client_termfeatures is the answer.
    stubdir = tempfile.mkdtemp(prefix="doomt-tmuxstub-")
    stub = os.path.join(stubdir, "tmux")
    with open(stub, "w") as f:
        f.write("#!/bin/sh\necho '256,RGB,clipboard 1'\n")
    os.chmod(stub, 0o755)
    home = tempfile.mkdtemp(prefix="doomt-pty-")
    g = Game(data_home=home, doomwaddir=os.path.dirname(wad),
             extra_env={"COLORTERM": "", "TMUX": "/tmp/doomt-stub,1234,0",
                        "PATH": stubdir + os.pathsep +
                            os.environ.get("PATH", "")})
    try:
        g.pump(1.5)
        g.send(b"\n", 3.5)
        check(PROBE_QUERY not in g.out,
            "tmux: the escape probe is skipped under TMUX")
        check(b"38;2;" in g.out,
            "tmux: RGB in client_termfeatures upgrades to half-blocks")
        g.send(b"\003", 2.0)
        check(g.wait_exit(), "tmux: exits cleanly after the probe")
    finally:
        g.kill()


def main():
    wad = find_wad()

    test_no_wad_flow()

    if wad:
        test_playable_flow(wad)
        test_data_dir_flow(wad)
        test_ctrl_c_flow(wad)
        test_probe_detection_flow(wad)
    else:
        skip("playable pty flow (no WAD found: set DOOMWADDIR or put "
             "doom1.wad in ~/.local/share/doomt/)")

    print()
    if fails > 0:
        print("%d test(s) failed (%d passed, %d skipped)" % (fails, passes, skips))
        return 1
    print("all tests passed (%d passed, %d skipped)" % (passes, skips))
    return 0

if __name__ == "__main__":
    sys.exit(main())
