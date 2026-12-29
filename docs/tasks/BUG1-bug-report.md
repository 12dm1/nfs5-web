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
- Test: `node web/tools/report_test.mjs --wasm <module folder>` (57 checks: server, window on a desktop and a phone screen; no game needed).

## Attach my save (user 2026-12-29, released 2026-12-29 09:37 UTC)

A player reported an Evolution bug that could not be repeated; he plays without an account, so his save was only in his browser.

- A switch in the window, **off** until the player turns it on, off again after a Send. It is shown only when this browser holds a player's
  profile. It says what goes: how many players, the size, "names, careers, garages, settings"; the list "Sent along with it" has it too.
- Sent: the SaveData folder of this browser as the same zip the cloud saves use, in base64 inside the report (`save`), 640 KB at most (the
  largest cloud save on the site: 290 KB; nginx takes 1 MB). It also works while the game is open in another tab.
- `web/cloud/reports.mjs` checks it as a cloud save (`checkZip`, at least one profile), keeps `<id>.zip` beside `<id>.json` (0600) and
  notes `save: { profiles, size }`. A file that is no save: the report is refused with a hint to untick it. 300 MB of saves altogether,
  then reports are taken without them and the player is told. Nothing deletes old ones by itself.
- Get one: `deploy/reports.sh <ssh host> save <report number> <file.zip>`. "Restore from a file..." on a local main page takes it as it is.
- A server from before this refuses a report with a save (over 24 KB): page and server go out together, as a site release does.

Not checked: on the site itself (nginx, `reports.sh`), a real iPhone / Android.
