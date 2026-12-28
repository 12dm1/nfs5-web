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

## ERR2: more than "Script error." (released 2026-12-28 10:48 UTC)

Ten reports of 2026-12-27/28 from iPhones and an iPad (Safari 26 and 27) said only "Script error.": no file, no line. A browser hides an exception that way
when the script is not of the page's own origin: an extension's, or one that the app around the page adds. All our scripts are our own.

- `web/src/errtrace.ts`: on WebKit only (every browser of an iPhone, Safari on a Mac) the callbacks given to `addEventListener`, the timers and
  `requestAnimationFrame` run in a try/catch that notes the text and the stack and throws on. Other browsers are left alone.
- `msg` has the stack now (300 characters). New `more`: the event or timer it happened in, or "not in a callback of the page" (then it is not
  ours); Safari or the app; how many scripts and frames in the page are not ours (`extension`, `other site`, `inline`, `frame`: counts, no names);
  the last kind of input and how long before (no key, no text).
- New kind `after`, once per page: how many frames the game drew in the 5 s after its first exception. 0 = it hung.
- Addresses inside an extension lose their id. Still no name, account or address.
- Test: `web/tools/script_error_test.mjs` (Chrome that calls itself an iPhone, real "Script error." from another origin). A real iPhone has not been tried.

## ERR3: a crash of the game itself (released 2026-12-28 10:48 UTC)

A player's "error 134 after the first level in Evolution when I try to proceed, in several browsers". 134 = an exception in one of the game's threads
(`web/src/host/game-worker.ts`); the page showed "The game stopped with an error (134)" and nothing was sent.

- New kind `crash`: `msg` = the exception and the functions it went through, innermost first (`s4d2b80` = sub_004d2b80, ours by name); `more` = the last
  5 lines the game said about itself (screen, track, car bought). Lines about saves and files are left out: they have the player's name in them.
- An end with another code than 0 is sent too. `main.ts` onExit no longer stumbles over a stage that is gone.
- Checked by breaking a local game on purpose: the report arrives, "Start again" is shown.
- **Not reproduced.** Local, x8 speed, no trap: first tournament (both races, left by Space, Esc, the replay bar), 356 A Cup, the end of the Classic era
  (events marked as done in memory, last race driven), prize car screen: race, decline, practice run; the Golden era's shop. With the storage refused,
  with the online overlay, high and low graphics, mods off. Not tried: normal speed for a whole race, a race in the Golden era, a damaged car,
  a lost race, a signed-in account, Firefox, Safari, the live build itself.
- Fixed on the way: the race for an era's prize car (kind 10, its practice run 11) was "at race" for the overlay (`pu_online_race`), so "Join when
  possible" could take a player out of a race that is offered only once. It is "at career" now, like the other evolution races.

## ERR4: error 134 found and fixed (2026-12-28)

The first two `crash` reports came 7 and 20 minutes after ERR3 went live (Windows: Chrome + nvidia, Edge + amd), both with the same functions:
`sub_0046dae0 < sub_004eeba0 < sub_004f4fa0 < opp_shadows < sub_004f4fa0 < sub_004f4e50 < sub_004f1ea0 ... < sub_004d3420`: the frontend starts again after a race.

- `opp_shadows` (CARS2, 2026-11-23: opponents 8..15 in menu races) built 14 opponent cars once and kept them. Their part lists (car +758, +75C) are in the
  frontend's own memory (pool "FEMemory", `004E0760`), which is given back when the frontend ends, at every race of any kind.
- The next frontend read the old places. The memory comes back zeroed, so mostly the lists looked empty and nothing happened; where the pool lay a little
  differently or somebody had the place by then, `004EEBA0` found an end below the beginning, moved memory for ~20 s ("no Present") and left the memory: 134.
  Otherwise the lists were written into memory that was not theirs (what else that broke is not known).
- Fix (`runtime/pu_ext.c` OPP2): the 14 cars end with the game's own 7 (`sub_004f4ec0`, the accessor's destructor) and are built again with the next ones.
- Checked: the kept addresses put on the next menu's data: the released build breaks off with the players' own stack, twice of two; the fixed one goes on, three of three.
- Released 2026-12-28 12:05 UTC (wasm 86d2e216b928); seven reports of it from 10:55 to 12:00. A page opened before the release still has the bug.

## ERR5: the crash between the garage and the used cars (2026-12-28)

One `crash` report at 13:29 UTC (Windows, Edge, nvidia, 20 minutes in the game): `memory access out of bounds < pu_fe_capture < pu_hook < guest_hook < sub_004d2f30`.

- `pu_fe_capture` (FE1, `runtime/pu_cube.c`: the menu's reflections) notes the scene objects a menu frame draws between 004D2FEA and 004D3091 and films one face there.
  The used cars' screen draws its own car (`ID_Used3DCar`, 004C0A90) after 004D3091, so that car waited for the next frame.
- Left for the garage, the screen and its car are deleted; when the garage's own car was not drawn in the first frame yet, the deleted one was read. What lay there
  by then decided: mostly the old numbers (nothing seen), sometimes others (pose 00000021 seen twice), an address outside the memory ends the game.
- In 1950 there are no used cars, so a new career does not show it.
- Fix: `pu_fe_begin_view` forgets what was drawn since the last view.
- Checked with measurements (year 1962, one car sold so that the market has cars, back and forth): before 10 visits, at least 6 reads of a deleted car; after 13
  visits, none. The crash itself did not come in the local copy (25 visits).
- Released 2026-12-28 13:51 UTC (wasm f56f6a59d74b, page 202612281349). A page opened before the release still has the bug.
