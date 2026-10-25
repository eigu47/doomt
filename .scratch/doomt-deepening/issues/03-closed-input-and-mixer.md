# 03: Closed input parser and mixer

**What to build:** The Kitty keyboard protocol parser and the audio mixer stop publishing their internals. The parser's state machine (CSI accumulator, held-key bits, pending-release ring, queue rings, escape timeouts) becomes private behind a heap handle; its header shrinks to the functions callers already use, and three identical copies of the typed-event dispatch collapse into one internal helper. The mixer's lock and the OPL chip internals become private the same way; its header stops reaching into the OPL player. Test suites update mechanically; nothing changes for the player.

**Blocked by:** 02 (closed video output) — edits the same backend glue files; must land after it. The two halves (input, mixer) are independent of each other and can be done in either order inside the ticket.

**Status:** ready-for-agent

- [ ] The input parser is an opaque heap handle: new/free plus the existing five public functions (feed, poll, exit-requested, layout key); parser state and its size constants are private.
- [ ] One internal dispatch helper replaces the three verbatim copies of the typed-event dispatch inside the parser.
- [ ] The input unit tests pass with mechanical updates only (same functions, opaque handles).
- [ ] The audio mixer is an opaque heap handle: new/free plus the existing control functions and the render entry point; the mutex discipline is unreachable from outside.
- [ ] The mixer header no longer includes the OPL player header; the engine sound glue keeps access to the GENMIDI bank type through the player header directly.
- [ ] The audio unit tests pass with mechanical updates only; the audio path is byte-identical.
- [ ] ptytest passes unchanged and byte-for-byte (strict behavior freeze).

## Comments
