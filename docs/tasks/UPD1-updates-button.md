# UPD1: the "Updates" button of the PLAY page (released 2026-12-29 09:37 UTC)

User 2026-12-29: many changes go out at once; a button on the main page opens a window with what was added or fixed, from top to bottom,
**without dates**, important entries in bold. A lamp on the button: lit at a first visit and when something came out since the player last looked;
it goes off when he opens the window. Mock-up and answers: button first in the column right of PLAY, a yellow light on its corner, a small yellow dot
at the entries that are new for a returning player, the section "What's new" further down stays as it is.

- The list: `web/src/updates.ts`, blocks with a number `n`, the newest on top. **Before each release that players notice: a new block, n one
  higher**, only with what the release really holds. A release without a block does not light the lamp. "* " in front = bold.
- What this browser has opened: `nfs5.updates` = that n (localStorage). None = a first visit: lamp, but no dots. A lower n: lamp, dots at
  the blocks above it. Without a storage the lamp goes off for this visit only. Several tabs follow each other.
- Code: `web/src/play.ts` (updates), `web/src/play.html` (`#upd`, `#dlg-upd`).
- Test: `node web/tools/updates_test.mjs [--wasm <module folder>] [--shots <folder>]` (desktop, phone, phone on its side, no storage).
