/* term.c — the terminal lifecycle; see term.h for the contract.
 *
 * Bytes written on enter, mirrored on leave:
 *
 *   enter: CSI ?1049h   alternate screen (save cursor, switch, clear)
 *          CSI ?25l     hide the cursor
 *          CSI >11u     kitty keyboard protocol: disambiguate escape
 *                       codes (1), report press/repeat/release (2),
 *                       report all keys as codes (8)
 *   leave: CSI <u       pop the keyboard protocol
 *          CSI ?25h     show the cursor
 *          CSI ?1049l   back to the normal screen as we left it
 *
 * A terminal that supports none of this ignores the CSI requests and
 * everything still works through the legacy byte paths.
 */

#include "term.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <termios.h>
#include <unistd.h>

#include "video.h" /* the reply parser (pure half of the probe) */

static struct termios saved_tio;
static int raw_active;

static volatile sig_atomic_t exit_flag;

void term_request_exit(void)
{
	exit_flag = 1;
}

int term_exit_requested(void)
{
	return exit_flag != 0;
}

static void term_signal(int sig)
{
	(void)sig;
	exit_flag = 1;
}

/* write(2) a string literal to stdout, ignoring partial-write retries
 * (the terminal is always writable during setup/teardown).
 */
static void term_puts(const char *s)
{
	size_t len = strlen(s);

	if (write(STDOUT_FILENO, s, len) < 0)
		return; /* best effort: a closed stdout needs no cleanup */
}

ssize_t term_read_input(unsigned char *buf, size_t cap)
{
	if (!raw_active)
		return 0; /* no raw mode: reads would block */
	return read(STDIN_FILENO, buf, cap);
}

int term_enter(void)
{
	struct termios tio;
	struct sigaction sa;

	if (!isatty(STDIN_FILENO))
		return 0; /* no keyboard; run without input */

	if (tcgetattr(STDIN_FILENO, &saved_tio) != 0)
		return -1;

	tio = saved_tio;
	cfmakeraw(&tio);
	tio.c_cc[VMIN] = 0;
	tio.c_cc[VTIME] = 0;
	if (tcsetattr(STDIN_FILENO, TCSANOW, &tio) != 0)
		return -1;
	raw_active = 1;

	/* Ctrl-C/kill reach the main loop as an exit request (raw mode
	 * has ISIG off, so Ctrl-C arrives in the byte stream instead,
	 * parsed by input.c; these catch a signal from outside).
	 */
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = term_signal;
	(void)sigaction(SIGINT, &sa, NULL);
	(void)sigaction(SIGTERM, &sa, NULL);

	(void)atexit(term_leave);

	term_puts("\033[?1049h");
	term_puts("\033[?25l");
	term_puts("\033[>11u");
	return 0;
}

void term_leave(void)
{
	static int left;

	if (!raw_active || left)
		return;
	left = 1;

	/* Drain pending input so no keystroke typed at the exit prompt
	 * leaks into the shell.
	 */
	unsigned char buf[256];
	while (term_read_input(buf, sizeof(buf)) > 0)
		;

	term_puts("\033[<u");
	term_puts("\033[?25h");
	term_puts("\033[?1049l");
	(void)tcsetattr(STDIN_FILENO, TCSANOW, &saved_tio);
	raw_active = 0;
}

/* --- The truecolor probe -------------------------------------------------------
 *
 * Sent once at DG_Init (ticket 07), after term_enter has the tty in
 * raw mode and on the alternate screen: any terminal that cannot parse
 * the query (Apple Terminal, PuTTY) splats raw bytes instead of
 * answering, and those are wiped by the first frame's clear. The
 * window closes within TERM_QUERY_TIMEOUT_MS, so no keystrokes typed
 * at that moment are lost — they are drained too.
 */

/* XTGETTCAP: caps RGB (524742), Co (436f) and Tc (5463), hex-encoded
 * names. RGB before Co before Tc so xterm's stop-at-first-unknown
 * batch answers both known names before echoing the unknown one.
 */
#define TERM_QUERY_TRUECOLOR "\033P+q524742;436f;5463\033\\"

static int64_t term_millis(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int term_query_truecolor(int timeout_ms, struct video_probe *out)
{
	unsigned char buf[512];
	struct pollfd pfd;
	int64_t deadline, drain_deadline;
	size_t len = 0;
	int answered = 0;

	out->truecolor = VIDEO_PROBE_UNKNOWN;
	out->colors256 = VIDEO_PROBE_UNKNOWN;

	if (!raw_active || timeout_ms <= 0)
		return -1;

	pfd.fd = STDIN_FILENO;
	pfd.events = POLLIN;
	pfd.revents = 0;

	term_puts(TERM_QUERY_TRUECOLOR);

	deadline = term_millis() + timeout_ms;
	for (;;) {
		int64_t now = term_millis();
		ssize_t n;
		int r;

		if (now >= deadline)
			break;
		r = poll(&pfd, 1, (int)(deadline - now));
		if (r < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (r == 0)
			break; /* the window closed with no answer */
		n = read(STDIN_FILENO, buf + len, sizeof(buf) - len);
		if (n <= 0) {
			if (n < 0 && errno == EINTR)
				continue;
			break; /* EOF or error: nothing more will come */
		}
		len += (size_t)n;
		video_parse_truecolor_reply(buf, len, out);
		if (out->truecolor == 1 ||
			(out->truecolor != VIDEO_PROBE_UNKNOWN &&
			out->colors256 != VIDEO_PROBE_UNKNOWN)) {
			/* A truecolor yes ends it immediately: no
			 * further answer can improve the verdict. */
			answered = 1;
			break;
		}
		if (len == sizeof(buf)) {
			/* A flood that never forms a reply: stop
			 * trusting the accumulation.
			 */
			break;
		}
	}

	/* Settle: stragglers (a second reply, or the first one from a
	 * slow link) land just past the deadline; drain without
	 * re-parsing so they cannot leak into the input parser.
	 */
	drain_deadline = term_millis() + TERM_DRAIN_MS;
	for (;;) {
		ssize_t n;
		int r;

		if (term_millis() >= drain_deadline)
			break;
		r = poll(&pfd, 1, TERM_DRAIN_MS);
		if (r <= 0)
			break;
		n = read(STDIN_FILENO, buf, sizeof(buf));
		if (n <= 0)
			break;
	}
	return answered ? 0 : -1;
}
