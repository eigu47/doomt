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

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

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
