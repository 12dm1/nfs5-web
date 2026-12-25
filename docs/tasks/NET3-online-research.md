# NET3: what else is wrong online (research, 2026-12-25)

User: "research other network problems, about 6 hours", after HPNET1; then "a chat message takes about 30 seconds". Six tracks, each in its own
copy of the working tree, at most 6 real games at once on one PC, a proxy for delay, loss and breaks, the live server's logs (read only).
CONFIRMED = seen in a game, SERVER = seen with the real server code and model clients, CODE = only read.
All the fixes below are in since 2026-12-25 (user: "deploy everything").

## By weight, for the players

| # | What the player sees | Known how | Cause | Fix |
|---|---|---|---|---|
| 1 | A break of the line of 1-4 s throws him out of the race or the room, no word; while loading he hangs 40 s. Live: 6 of 110 races with 2+ players | CONFIRMED | every WebSocket gets a new address; the server drops the player when the socket closes | a session that keeps the place 30 s (20 s while loading). M, tried in games |
| 2 | A restart of the server (every deploy) leaves everybody in a dead room or race, "Connection lost." after 18-68 s | CONFIRMED | the new server knows nobody and does not answer | told within seconds (S); a planned restart hands the games over (M). After "Connection lost." he still has to go Back, Back, Online |
| 3 | A chat line takes 14-30 s (rooms that have raced with bots, after somebody comes in) | CONFIRMED | the live server keeps every record of the race and sends each as one message; the browser's queue holds 64; the rest comes again once a second, the chat line behind it | records packed, at most 40 messages on their way. S: 14.0 s -> 0.2 s |
| 4 | Esc in the loading screen hangs all the others for ever (races with bots) | CONFIRMED | the bots follow the start signal of the one who left | S (one line) |
| 5 | One player parked in a race blocks the room: START and EJECT do nothing | SERVER | the race ends only when all are out | START again goes on without him, EJECT works. M. Open: the creator himself is the parked one |
| 6 | A broken or hostile page stops online for everybody (> 60 s), or fills the memory until the service restarts | SERVER | no limit on what a page sends or leaves unread | limits per page. S |
| 7 | After his PC stood for some seconds, he and the others see each other up to 280 m from the real place, 4-5 s for each second lost; when he runs the bots, all bots | CONFIRMED | lost time is made up at 1.2 x speed only, packets are ignored meanwhile | what is over half a second behind is left out. S. Price: he loses that time, see "To decide" |
| 8 | After a stall on a slow line a car drives by itself for up to 23 s, up to 191 m off | CONFIRMED | the game's "late" mark goes only after 9 fresh packets in a row | S |
| 9 | The creator's line is silent for some seconds: bots and police stand or run off, up to 507 m | CONFIRMED | his PC drives them | handed to the next player after 2 s. M |
| 10 | Race times are unfair: a PC that stood for 5 s has 2.4 s less in the table; in "24 hours" it drives longer than the others | CONFIRMED | the race's clock stood too | same fix as 7 |
| 11 | On forked roads and circuits another car is on the wrong stretch: wrong places, up to 56 m off its line, a bot jumps 2220 m when its driver leaves | CONFIRMED | the place on the road is searched from the last one | the owner's place goes with the packet. S-M: 623 of 4018 wrong -> 4 of 2800 |
| 12 | The picture freezes for 2-19 s on leaving the lobby or a dead room | CONFIRMED | ours: runtime/win32_ext.c ignores the time the game wants to wait | S |

Career tournaments: giving up every race of a rally event wins it and its prize (6 of 27 events; CONFIRMED); reversed races are driven forwards (14 of 27;
CONFIRMED); a quick race before, then MODE "career": race 1 is lost (CONFIRMED); a newcomer has the points and the name of who sat there before (SERVER). All S.

Smaller, with a fix: from the second race on the last one to finish may see the results for a moment only (CONFIRMED: 2 ticks in place of 8 s); START while somebody comes in;
the dead join screen when the creator leaves in that moment; a newcomer counts as ready; a joiner can change the others' settings; a full disk
stops the server; 16 connections per address (now 64: schools, mobile carriers); a hidden tab's car is 14 m off (1.3 m with the fix).

Without a fix yet: crashes with traffic happen on one PC only (39 of 67; each PC runs its own traffic; M-L); below 80 kbps the race falls behind without end;
no sign of a bad connection; a silent player's car flies straight on for up to 4 s; Russian letters vanish in the chat; a click on a player's row makes
the chat private without a word; RACE says nothing while somebody is not ready; "~3.2" behind the room's name; when the whole site is away the picture stands still
without a word (goes on by itself).

Fine: finish times are the same on both PCs to the hundredth; ordinary delay and loss (another car is 0.1 m off at 60 ms, 1 m at 600 ms); 192 players at
once take about 30 % of one core of this PC; weather, hour and laps of "24 hours" are the same; 7 races in a row leave nothing behind.

User 2026-12-25 on traffic: to be made for online games some day, very much later. The crashes with traffic wait for that.

## To decide
- 7 / 10: a PC that stands for more than half a second loses that time in the race. Fair for the others, hard on weak PCs. On this overloaded PC it also fired without a
  real stall. Way between: only from 1 s on.
  Decided by the user 2026-12-25: 1 s (LATE_MAX 64). Tried in a race: a stall of 0.8 s is made up, nothing lost; of 4 s, 3.9 s are left out and about a second
  later the car is within 0.1 m on both PCs.
- 1: patience of 30 s in a race: the others wait that long for the results of somebody who is really gone (as today).

Low frame rate (a player's complaint the same day): not the network, see `FPS1-weak-machines.md`.

## Combined copy
server + conn_on_server + chat + quality + clock + review + modes, joined by hand (`net2/labs/all`). Server tests: lobby 26 of 26, tournaments, reconnect, broken
connections in lobby, room and race (0.5 to 25 s: place kept; 40 s: out and told), both kinds of restart. Real games, 45-60 s each: hot pursuit with
two players and a break of 4.3 s and 0.1 s (both came back to their places), career,
"24 hours" with a break of 2.5 s (back in his place). Refuted while looking: a wrong number of cars when a player leaves while the race is built.
Not tested: real phones; a whole evening with more than 3 players.

## Pages left open over a deploy
User 2026-12-25: "those players have to be made to reload the page". Nothing on the server can reload a page that is open, so:
- the page names its online format when it connects (`web/src/net/lan.ts` LAN_PROTO); the server has its own (`web/online/netgather.mjs` FORMAT). **Raise both by one when
  the messages of a race change.** A page below it gets one line in place of the list of games ("New version: reload page"), the reason in the chat every 20 s,
  and can neither create nor join. Tried with the very page and module that were live before (2026-12-21): it shows both; JOIN says "The host of this game is running a
  different version."
- a new page hears of a new build once a minute (`/here` answers with `dist/build.txt`) and shows a bar with Reload / Later over the menus, never over a race
  (`web/src/update.ts`). Pages from before this deploy do not have it.
- the session's number travels as a WebSocket subprotocol, not in the address: nginx does not write it to its log.
