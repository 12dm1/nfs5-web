# ON3: seeing who is online

Research 2026-12-27. **Status: built 2026-12-27 as section 6 says (which overrides section 4): `docs/tasks/ON3-online-overlay.md`; released the same day.** A player's request: "Online interface I'd make like in the NFS 2/3/4
web versions, where you see how many players".

## 1. What the other sites do (nfs2se.xyz, nfs3.xyz, nfs4.xyz; one author, one code)

Read from the live pages and from github.com/mrz944/nfs3-web and nfs4-web. The repositories have **no licence: ideas only, no code**.

| Piece | How it works there |
|---|---|
| "Right Now" on the start page | three large counters: players / players online / rooms; asked every 15 s (`/__live`) |
| What "players" counts | every page open on the site, the start page too (`watchers.size`), at least 1. Our "playing now" counts only shown game tabs, so the two numbers cannot be compared |
| Names | everybody in a listed room, marked racing or in the lobby |
| Open Rooms | a list on the page before the game starts: room, race, players n/8, ping, JOIN |
| Quick Race | one button: the fullest room that waits, else a new one |
| Empty state | "Nobody online right now: Quick Race opens a room and waits for others" |
| Invite link | `#room=code` goes straight into the room |
| Bringing people together | daily race at fixed hours with a countdown and a Join link 10 min before; Web Push "Notify me when people race"; a Discord bot that posts a room waiting for 30 s, at most one per 10 min |

Their lobby is a page (HTML), the game's own network menus are driven by an autopilot. Ours stays in the game's menus (user 2026-11-13).

**A counter alone does not fill the rooms**: at the time of reading nfs3.xyz showed 18 players, 0 online, 0 rooms; ours 8 playing, 0 online.
One sample, their history is not public.

## 2. What we have

- PLAY page: a grey line "8 playing now · 0 online · last online race 6 h ago" (`play.html` `#now`, `/now.json`, every 30 s). No rooms, no names.
- In the game: nothing until Online is pressed; the login takes about 7 s, then the list may be empty.
- The server already knows the rooms (`netgather.mjs status()`: mode, racing, players, bots); `/lan-status` is public.

## 3. What happens to those who press Online (live server's logs, 2026-12-09 to 12-27, 17.8 days)

Own tests are in the numbers. A visit = one account, breaks under 2 min joined (one press of Online logs in three times: normal).

| | |
|---|---|
| Visits | 354, about 20 a day |
| Never met anybody | 222 (63 %) |
| ... of these with another game page open somewhere at that moment | 209 of 222 |
| Median open game pages at entry | 4, own one included (forgotten tabs included) |
| Median length of a visit: alone / with somebody | 24 s / 11 min |
| Met somebody -> raced a human | 93 of 132 (70 %) |
| Rooms that got a second human | 50 of 166 (30 %) |
| How long a creator waits alone (median) | 2 min |
| Time with 2+ players online / 2+ game pages open | 3.8 % / 74 % |
| Visits by hour | most from 12 to 21 UTC; Friday and Saturday most |

(The length depends both ways: who stays longer also meets more people.)

**The problem is not the counter but that the others do not know.** People are there, in single player, and nobody tells them that a room is
open. Who meets somebody mostly races.

## 4. Proposal

**Step 1: page and server, no wasm build**

1. PLAY page: a "Right now" block with three large numbers: in the game / online / open rooms, and the list of rooms: creator, mode,
   track, laps, n/8, Open or Racing. `/now.json` gets the rooms; track and laps are in the game's record (+26, +22; ON2), the page has the names.
   Names through a filter (they are typed by players).
2. Empty state that says what to do: "Nobody is racing online. Open a room and everyone in the game is told."
3. **A line over the game for players in single player's menus**: "Max opened a room: Le Mans, 24 hours. Main menu -> Online". `toast()` in
   `main.ts` exists and shows in fullscreen too; `_err.stage` tells menu from race. Never in a race, once per room, at most one per
   10 min, with a switch.
   Speed matters: a creator waits 2 min, `/here` asks once a minute. Either every 15 s, or pushed through the `/lan` socket, which every game page
   holds open from its start.
4. The creator is told as well: "5 players in the game were told, wait a moment".

**Step 2: straight into the room (wasm)**

5. `/game?online=1` and `/game?join=<id>`: a JOIN button on the page and a link for friends. The login by itself exists (`online_auto`), choosing a
   game and `JOIN` exist in the test code (`nettest.c` `online_tick`, steps 5 and 6).
   To check: a new player without a profile has to type a name first.
6. Quick race: the server names the fullest open room, else the game creates one.
7. Main menu: "online (3)". The text is ours (`pu_ext.c`, string 12403). Not checked: whether the menu asks for it again while it is on the screen.

**Step 3: an appointment**

8. Race hour every day at 18:00 UTC (20:00 Kyiv, 19:00 Berlin) with a countdown in the visitor's own time.
9. "Notify me" (Web Push; on an iPhone only for a page added to the home screen), later a Discord channel.

**Not proposed**: a lobby in HTML as on nfs3.xyz. Much more work, against the decision of 2026-11-13, and it does not bring people together by itself.

## 5. How to see whether it helped

The same count over two weeks: visits that never met anybody (63 % now), rooms with a second human (30 % now).

## 6. The online overlay (user 2026-12-27)

**Decided by the user**

- First time in the main menu: a window says that there is an online mode, that finding others can be hard, and asks whether the game shall tell when
  somebody wants to race. "No, not interested" = no overlay at all, with one message where to turn it on again.
- "Yes" = a small overlay: join as soon as possible, not interested, and the numbers (in the game, ready, open games).
- Somebody is found: a window with a 15 s countdown, then he goes in by himself. Who has not moved for 7 s is away and is not offered anything.
- In another tab: a sound and the tab's title. In a single race: a small quiet line with "Join now" (leaves the race for the room) and "Not during races"
  (no such lines any more, only questions in the menu), no window. In evolution and Factory Driver: not asked, "join" is paused.
- Two or more ready and no open room: the server makes the room, its settings can be changed. It starts by itself after 60 s, the chat says so.
- Who makes a room himself: the chat says that the others are told in 10 s (when there is somebody to tell), and later, when nobody agreed, that
  sorry, nobody is ready to play online right now.

**Added by me, on the page for him to correct**: an open room comes before a new one, the fullest first; the 60 s run from the second human and
stop when one is left; who comes in the last 15 s gets 15 s; no calls to a room that races; quick race + bots on a random track; names through a
filter; texts in English; the same three numbers on the PLAY page; an offer missed by an idle player comes with his first movement.

**Answers of the page (user, 2026-12-27, second round)**

- `q-place` top right. `q-text` the honest text ("... it is not always easy to find somebody to race ...").
- `q-pad` the windows are the game's own, the overlay works by mouse and one pad button.
- `q-often` who is not in the queue is asked at most once in 10 minutes; two "Not now" in a row = silence until the next start.
- `q-friends` a setting of the created game: "Private Lobby" No / Yes.
- `q-keep` "Join when possible" is remembered between starts (he asked what the "week" in the question meant).

**Follows from them (mine, on the page)**: the 10 s stand still while the creator is in the settings;
pad button Back; in a race the keys 1 and 2 (pad: Back, d-pad down), as there is no cursor; "ready" counts only players whose game is open
(since 2026-12-28 not those who have been away from the keyboard for more than 10 minutes: one page left open was "1 ready" all night).

**Third round (user, 2026-12-27)**

- `q-private` a private lobby is seen in the list and has a code of two letters ("JL"). The chat writes it when the creator sets Private Lobby to Yes.
- `q-back` "join" still on from an earlier start: the first window waits for a button, after that it goes in by itself again.
- "Join when possible" is a checkbox, OFF by default (his question "is that all right?", answered yes: who is only asked still makes a room with who waits).

**Mine for the code**: new for every room, no I and O, typed by the key's place when the layout is not Latin, five wrong tries = a minute's pause; the
server checks it and refuses the JOIN. The game has no room password of its own (only the one of the connection to the server, 0055B550), so the page
draws the window for the two letters (the pad's on-screen keyboard is there: `web/src/padkb.ts`).

**Open**: nothing. Waits for his word to build.

**Checked in the code**: settingsMP.lay has a free place (326,47: the damage box that `tools/lobby_layouts.py` hides there); pad button 8 (Back) is used
neither by the menus (`input.ts`) nor by a race (`pu_pad_input`); digits cannot be bound in the options (OPT1); a race can be left by code
(`menu_quit` in `nettest.c`). **To check first when building**: whether the game's own window can show a running countdown, else the seconds
stand in the overlay beside it; whether the digits do anything in a race.

**What is there already**: the game's own yes/no window (`pu_demo.c`; a new profile gets that question first, ours comes after it), the login and
JOIN / READY / PLAYGAME by code (`nettest.c`, partly test code), server lines in the chat (`netgather.mjs`), race or menu known to the page.
**Missing**: the page does not know evolution / Factory Driver (the game has to tell its kind of race), the matching on the server, the overlay.
One press of Online logs in three times: count and announce a player only once.
