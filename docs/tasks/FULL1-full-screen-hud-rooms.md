# FULL1, NOW2: full screen, the HUD's size, the rooms on the main page (2026-12-28)

A player: "even F11 doesn't work", "numbers in HUD are too small". The user: a small message at the start on a computer (press F11), F11 no
longer the draw distance, the HUD size in Mods, and on the main page who is in the rooms, on which track, in which mode.

## F11

- The page took every key of the game's table from the browser, F11 too, and in a race the game has a use for it: `0044F220`, called from the race's key
  handler `004152E0` (binding 15), steps the "View Distance" option [00657D70] through 0.5, 0.67, 0.83, 1 of the distance: from the longest straight
  to the shortest.
- `web/src/input.ts` `key()`: F11 (and Control + Command + F, a Mac's) stays with the browser and does not reach the game.
- `patches/exe_v35.txt`: `0044F220` returns at once, so no other way to that key does it either (the phones' on-screen keyboard has an F11). The option
  in the menus stays.
- `web/src/fullhint.ts`: "Press F11 for full screen" at the bottom for 9 s at every start, on a computer only; not when it is full screen already,
  and away as soon as it is. No button on a computer: from a page's own full screen Esc leaves, and Esc is the game's pause.

## HUD size

- The "Mods" window (MODS1): Normal / Large / Extra large = `HUD_SCALE` 0.67 (as on the PC) / 0.85 / 1 (as large as in 2000). Kept in `nfs5.mods` as
  `"hud": "<id>"`, nothing for Normal; it does not count as a mod that is off. The pause menu and the results grow with it.

## NOW2: the rooms

- Over "open rooms" and "online races in progress" (mouse, finger, Tab): each room's track, "(night)", "reversed", the mode, the players, the bots.
- `web/online/netgather.mjs` `raceOf`: the frontend's records of the room, 0C TRACKLOCALEID0 (the id of the track's name), 0D TRACKDIRECTION0, 1F the
  time of day (TOD1). `web/server.mjs`: the names (300..315 stock, the added ones from the mod layer's `nfs5ext.names`), `/now.json` `rooms`.
- A private room shows how many are in it, no names and no track. Rude names are "A player", as in the overlay (`cleanWho`).
- With an online server from before this the list has the mode and the players, no track.

## Checked

`web/tools/play_test.mjs` (the main page: mouse, finger on 360 px, keyboard, no rooms, the HUD choice), `web/tools/full_test.mjs` (the line, F11 and
the three HUD sizes in a race). A real online race of two: the list said Landstrasse, the game had loaded `germany`.
Not checked: a Mac's keys.

## SAY1: a line of the server in the rooms' chat (2026-12-28)

User: tell the players in the lobby that there is an update. `deploy/say.sh <host> "<text>"` -> `standalone.mjs` `POST /say` -> `netgather.mjs` `say`: the
chat of every room that is not racing. Only from the server itself: nginx passes nothing but `/lan` and `/lan-status`, and a request with a proxy's
headers is refused. A release needs no empty lobby since: it waits until no race runs, a planned restart keeps the rooms, then the line goes out. The
menus have the bar "A new version of the game is out" besides (`update.ts`).

Released 2026-12-28 12:47 UTC between two races, with four players in a room: all four kept their places, the line reached them (wasm 41b8d8becab9).
