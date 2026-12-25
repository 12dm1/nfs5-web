# BUG1: "Report a bug" on the main page (2026-12-25)

User: a way to report a bug from the main page; chose the place beside PLAY, under Mods; no button inside the game.

- `web/src/play.html` / `play.ts`: the button and the window (`dlg-bug`): the text, an optional contact, and an open list of what goes
  along with it (device, browser, graphics card, screen, processor, mods that are off; the account's name when signed in). The text stays
  after a Close and after a failed Send.
- `web/cloud/reports.mjs`: `POST /report`. One file per report, `<id>.json`, in `--reports` (default `<cloud folder>/reports`, on the site
  inside the service's own state folder, so the service file needs no change). The server adds the time, the build (first 12 digits of
  `nfs5.wasm`'s SHA-256) and the account. The address is not kept.
- Limits: 5 an hour and 15 a day per address, 300 a day for everybody, 5000 files; text 4000 characters. Control characters and direction
  marks are taken out (the list is read in a terminal). Other sites' pages are refused (X-NFS5 header + Origin, as for the accounts).
- Reading them: `deploy/reports.sh <ssh host> [how many]`, or on the machine `node web/cloud/reports.mjs <folder> [how many]`.
  Nobody is told of a new one: they wait there until somebody looks.
- Test: `node web/tools/report_test.mjs` (35 checks: server, window on a desktop and a phone screen; no game needed).

Not checked: on the site itself (nginx, `reports.sh`), a real iPhone / Android.
