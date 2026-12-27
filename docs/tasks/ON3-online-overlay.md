# ON3: the online overlay (2026-12-27)

A player's request: see who is online, as in the NFS 2/3/4 web versions. Research, numbers and the user's decisions:
`docs/research/ON3-who-is-online.md` (section 6). This page: how it is built. **Status: released 2026-12-27.**

## What the player sees

- First time in the main menu (a new profile: after the Demo mode question): "This game has an online mode, but it is not always easy to
  find somebody to race. Shall we tell you when other players want to race?" "No": told once where to turn it on again, never asked again.
- "Yes": a small panel at the top right of the main menu, its sub-menus and the lobby: in game / ready / open, and the checkbox
  "Join when possible" (off by default, kept between starts; pad: Back). Under the mouse: "Ask me during races: on/off" (whether the race line is shown), "Not interested".
- **What it says in the menus is a message in the panel** (user 2026-12-27, instead of a window over the menu), yellow, left of the numbers; the menu
  works on under it. On a touch screen: the line at the top. Only the first question and "Not interested" are still windows.
  - "Join when possible" is on: "Online game found: <who>. Joining in 6... 5... 4..." with **Cancel** (nothing for 2 minutes, the checkbox stays on). It stands
    ("Are you here?") while he has not moved for 7 s; who left the computer in the very second it came is taken in, 6 s are less than 7.
  - Off: "Online game available: <who>." or "<who> wants to race online." with **Join** and **Not now**. It stays up to 10 minutes; at most once in 10 minutes,
    counted from his answer; two "Not now" = silence until the next start. He drives off without an answer: it is there again after the race.
  - Pad: Back is Join / Cancel while a message is up.
- **Small** (user 2026-12-27, with a mouse): "–" in the panel makes it the phone's button: a person and one number (ready players + open games), yellow while
  "Join when possible" is on, all three numbers in its tooltip. A click makes it full size again; kept between starts (`min` in `nfs5.online`). A message
  comes up beside it and leaves only the button behind.
- **In a single race** a line for 10 s: "Join now" (key 1, pad Back) leaves the race; "Not during races" (key 2, pad down).
  No answer: the question comes in the menu afterwards.
- Evolution (user 2026-12-27, changes the first decision): only its **race** is left alone (kinds 4 and 5, the practice run); its menus, also between
  the races of a tournament, are menus like the others, as a half-done tournament stays in the profile. Factory Driver: like a single race. Another tab: a sound and "Race found!" in the title.
- **The room**: two are ready and no room is open: one player's game makes it (quick race + bots, a random track). Its creator starts
  it (user 2026-12-27, GAR1: until then the server did after 60 s); the chat names him and asks him when everybody is READY.
- **A room somebody makes himself**: the others are told after 10 s (the clock stands while he is in the settings); the chat says how many
  were asked, who is coming, and after 40 s that nobody is there. He starts it himself.
- **Private lobby** (settings of a created game): nobody is asked, "Private" in the list, two letters in the chat; JOIN asks for them.
- **On a touch screen** (user 2026-12-27: the panel lay over the menu, a finger did not hit the buttons): the panel opens from a third button
  at the top (a person + one number, ready players and open games together, yellow while "Join when possible" is on) and closes with a tap beside it; the first question is a large
  window of the page (upright: in the black under the picture, on its side: at the bottom); messages and the race line are at the top, off the driving controls,
  and takes a finger while another one holds the gas. With a mouse everything is as above.
- PLAY page: playing now / ready to race / open rooms; "Online overlay" in Mods.

## Where it is

| Part | File |
|---|---|
| Rules: who is asked, rooms, the codes; the messages page <-> server are at its head | `web/online/match.mjs` (`T` = all times) |
| Its wiring: frame kind 0x50 on the /lan socket; `/status` `now` | `web/online/vnet.mjs`, `netgather.mjs` (`match.` calls; record +37h bit 0 racing, bit 1 private) |
| Panel, line, code window, what the player chose (localStorage `nfs5.online`) | `web/src/online.ts`, `mods.ts` `readOnline` |
| The button on phones, `onTap` (a finger's tap while others are down) | `web/src/touchbar.ts` |
| Keys and pad buttons that are the overlay's for a moment | `web/src/input.ts` `grab` |
| In the game: question windows, where the player is, the walk into a room, READY / START RACE, the private setting | `runtime/pu_online.c` (the lines page <-> game are at its head) |
| The settings box | `tools/lobby_layouts.py` (run `daytime_layouts.py` after it) |

New hooks: `004C2545` (chat sender), overrides `0050AA80`, `0050B6A0` (JOIN). String ids 30140..30145.

## Learned

- The yes/no window's text can change while it is open (vfn +30h; not needed since the messages are in the panel).
- The window list `[0069A05C]` always has the frontend's own windows: shown = +D8 or +DC not 0.
- READY of a slot is `CARS_INFO + 578h + slot * 580h`; the table is moved (`pu_cars.h`), the stock address 00658604 is dead. READY is
  a toggle: pressed twice it is off, and START RACE goes back to the menu without a word when somebody is not READY.
- PLAYGAME returns at once, the race is loaded after the frame. A hook in the menus' frame has to give the registers back.
- Never GOBACK on the main menu (`gamesetup`): the frontend ends up without a screen. The walk back from online did that since ON1 (`nettest.c`
  `online_auto` step 6): "back" was dead afterwards and the overlay did not know where the player was ("Not interested" left it there).
- The room's chat is empty every time its page opens: the server says the code again when the creator is back from the settings.
- After a race the creator had no car name in his own list (an old bug, the build without the overlay has it too): the create page empties it when it
  opens (`00509024`) and does not write it again when the car is the same. The server sends it back with his return (`netgather.mjs`, kind 0xbc).
- A finger leaves `:hover` on what it touched last: an empty checkbox looked ticked. Hover colours are inside `@media (hover: hover)`.
- A server line had a bot's name in front of it; it is "[server]: ..." now for every line of the server.

- The game refuses READY for everybody when one car in the room has no model here (0050A390), a bot's, too. The server gave bots the 959 in an
  installation without EA's add-on cars; it leaves out the cars whose `.crp` it does not have (`haveCar`, `server.mjs` -> `netgather.mjs` assignBotCars).

## What is counted

User 2026-12-27: a log of the feature, to see who uses it, refuses it, takes it off, joins. `web/online/stats.mjs` (the list of events is in its head).

- Kept: the time, a random number of the browser (`nfs5.online` id), what happened. No name, account or address. One line of JSON per event in
  `overlay-YYYY-MM.jsonl` beside the online server's logs, 12 months, at most 30 MB a month, at most 200 events of one page.
- The page tells what only it knows (start, the first question, the panel, the checkbox, "Not interested", Mods, "Not during races"); offers, answers, rooms
  and races come from the rules (`match.mjs` note). A page can only send the events and values listed in PAGE.
- A player who refused the overlay is counted, too: his answer, his starts, the rooms he joins from the list.
- The report: `deploy/overlay_stats.sh <ssh host> [days, 30]`, or on the machine `node web/online/stats.mjs <folder of the logs> [days]`.
- A browser is not a person: another browser, a cleared one or a private window is a new number. Races of PC players without a page have no number.

## Tests

- `node web/tools/lobby_test.mjs`: the server alone, a second; "overlay: ..." are these (two of them: what is counted, the file and the report).
- `node web/tools/overlay_test.mjs --case <case> --port <free port>`: real game pages in headless Chrome, about a minute each, at most two at a time
  (seven pages at once made them time out). `first` the question and "No"; `meet` two players from the question to the race; `own` a room of one's own,
  private, wrong and right letters; `small` made small, kept, messages beside it; `leave [--size]` "Not interested", then online and Back twice; `career --do evomenu|facmenu|evorace|facrace`; `back` both leave a race, every car is in the list again; `line` in a race; `quiet` "Not now", earlier tick, away; `looks` PLAY page, Mods;
  `phone --size 393x700|844x390 --do no|ask|line` a touch screen: sizes and places of the buttons, the line with the gas held.
- Every case of `overlay_test` ends with a look at what was counted (its WANT list) and that no name or address is in it.
- In a test page (`?env=` or `?seed=`) the overlay is off unless `online=1`.

Not tested: a real gamepad, a phone, the sound in a background tab, more than two pages, Firefox and Safari.

## Release

Went out with TOD1-TOD3 on 2026-12-27. Data: `settingsMP.lay` changed besides the list of TOD1; new server files `web/online/match.mjs`, `web/online/stats.mjs` (`push-web.sh` copies the folder).
Page, game module and online server belong together; an older page works on, it is counted and never asked.

## After the release: fixes of 2026-12-27 (in the evening release)

From the first hour on the site. Page and online server both change: the page part asks every open page to reload, the server part
needs a restart with an empty lobby.

- **A yes goes to the room that is there** (`web/online/match.mjs` `roomNow`, `roomSoon`). Ace was asked for Harry, Porsche made a room (#109), Ace
  said yes 5 s later and was sent to make a second one (#110): a room counted only once the others had been told of it, 10 s after it was made. Now a
  yes leads into any open room, also in those 10 seconds. Not into one whose creator is in its settings (he may be making it private); one younger than
  2.5 s is waited for. While such a room is there nobody is asked for a second one.
- **A question that went away by itself is not asked again for 30 s** (`T.quiet`): Carlton got three in 9 s. Not for "Join when possible": who ticked it
  is told at once. After "Not now" the 10 minutes stay as they were.
- **No storage** (`web/src/host/storage.ts`): Firefox refuses OPFS in a private window, with "Never remember history" and with blocked cookies
  (SecurityError at the first call; Firefox 162, tried in all three), and the game did not start (two players on 2026-12-27). It now plays from memory
  (`cfg.saves` 'memory', which was in the I/O worker but never switched on) and says "Private window or blocked cookies: your progress will not be
  saved." No cloud saves there. A storage that does not answer is asked again after 15 s and given up after 40 s, with a text of its own.
  Why it did not answer one player after a reload is open: nine reloads of Firefox here took 0.5-0.6 s each.
- **Error reports have the text in Firefox and Safari** (`main.ts` `errText`): their stacks come without the message.

Tests: `lobby_test.mjs` (three new cases, they fail on the code before), `no_storage_test.mjs` (Chrome with a storage that refuses or is silent, a
race without it; `--firefox private [--window]`, `--firefox reload`), `overlay_test.mjs --case twice` (a server's room races a second time).

Open: room #104. Its creator's game did not answer "room start" after the first race; the page had been in the background while the menus loaded. Not
reproduced (headless Chrome cannot hide a tab). `lan.ts` says "Connection lost" after 2.5 s of silence though the connection may be fine.
