# ERR1: automatic error reports

2026-12-25. The page sends its own errors to the site, without anything to click; "Report a bug" (BUG1) stays for what a player
wants to tell.

| Sent when | kind |
|---|---|
| an uncaught exception on the page | `exception` |
| a promise rejected without a handler | `rejection` |
| the game's start or main loop ends with an error | `page-error` |
| the browser takes the GPU away (driver restart, out of memory) | `gpu-lost` |

- One JSON line each: time, kind, message (200 characters), GPU, system and browser, graphics profile, screen size, `load` / `menu` /
  `race`, frames drawn so far. **No player name, account or address.** At most 5 per page load; the file stops at 20 MB.
- Only with `--error-log <file>` of `web/server.mjs` (the site's unit has it: `/var/lib/nfs5-web/error.log`); without it the page sends
  nothing (`errors` in `/test-dev.json`).
- Code: `web/src/main.ts` (`reportError`), `web/src/gpu/renderer.ts` (`onDeviceLost`), `web/server.mjs` (`POST /error`).
- Reading: `deploy/errors.sh <ssh host> [how many]`.

Checked in headless Chrome with the real page: a normal start sends nothing; an exception, a rejection and a destroyed GPU device arrive
as one line each; of nine more errors in a row only two get through (5 in all); broken JSON, a wrong version and more than 4 KB are
dropped.

2026-12-27 (UP1): a report also says where the game was: `stage` load, menu, loading or race, `track` in a race, `secs` since the page opened, `up` the pictures
sent to the card in the last 8 s and the busiest second of them. Before that `stage` said "menu" in a race too.
