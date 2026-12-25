# HPNET1: online hot pursuit, found and fixed (2026-12-25)

User: "debug the online hot pursuit so that everything works as it should": both players police, one of each, both racers, the
results page, single player too; smoke from the partner's wheels at speed; bots painted strangely, not as "similar cars" in
single player; the lobby's list should say that a game is in progress, and joining it should say to wait.

Pairs of games in headless Chrome on one server (`web/tools/online_test.mjs`), every scenario on the old code first.

## What was wrong

S = the server (`web/online/netgather.mjs`, `vnet.mjs`), C = the game (`runtime/`).

### The pursuit and its results

| # | Seen | Cause | Fix |
|---|---|---|---|
| 1 | Two police players: nobody could win or lose | each counted the other one as a racer | C: a police player is no racer |
| 2 | A joiner in a police car never got a result | arrests were known on the arrested player's PC only | C: state packet, 4 a second, for every car |
| 3 | The creator's cops never went after the joiner | another player's car had speed 0 for the cop AI (its own +33C; +EC0 comes from it) | C: `RemoteSpeeds`: the speed of its last packet |
| 4 | 30 s after the creator's own end everybody else's cops and bots stopped; the same when it quit | only slot 0 ran them | C: the driver = the lowest slot still in the race; the next one takes them over where they are |
| 5 | After a take-over the police stood still | their priority-6 task became the AI racer's: nothing found their road slice any more | C: `MakeLocal` keeps 0049AF70 for a police car (00410E5B) |
| 6 | The creator closes the tab: everybody thrown out of the race | the server removed the game | S: the race goes on without its creator, the game closes when the last one is back |
| 7 | The creator back in its menu switched the pursuit off for those still racing | its menu records went to them | S: nobody in a race gets menu records; everything stored comes when its menu is up |
| 8 | An arrested player had no place in the results, an arrest looked like "left" | no such result in the game's protocol | C, S: B7 with numbers that are no time: arrested, out, the police won / lost |
| 9 | Race Summary: one row, the own one | it lists players with a finish time | C: every racer: by time, still racing, ARRESTED, DNF; the police COPS WIN / COPS LOSE / On duty |
| 10 | A finish was judged on every PC by itself, times differed | | C: the owner's own time everywhere |
| 11 | The place did not count bots; the summary never opened when somebody had left without a time | 0048D770 / 0048D7F0 | C: overrides that answer from the results above |
| 12 | A police player who crossed the line after the last racer's end had a finish time | the lap hook asked for a result not known yet | C: `H_Lap` |
| 33 | Single player's results: an arrested racer had a place and "--:--.--", the police player "1st" and the seconds until the last arrest, also after it had lost (the racers then began at "2nd") | the places are the cars' order on the road as the race ends (00416AC0) | C: `pu_ext.c` `pursuit_places`, `summary_pursuit`: ARRESTED, COPS WIN / COPS LOSE as online; who has a time is placed by it |
| 13 | The light bars flickered on the joiner's screen, its radio was silent | the AI tick clears +ECC bit 2 in states 0..2 | C: `pur_net_chase_flags`, mirrored events |

### Cars on the partner's screen

| # | Seen | Cause | Fix |
|---|---|---|---|
| 14 | Tyre smoke at 130..200 km/h (and a skid sound) | a remote car's physics has no speed of its own: its wheels "slip" at 0.4..0.95 all the time, smoke from 0.5 on | C: the owner sends its real slip (header byte 3), smoke and sound take it |
| 15 | The partner's car 5..6 m (0.17 s) behind its place | 004A04A0 pulls it 8 % a tick and nothing else moves it | C: it moves with its own speed first; 16 states a second instead of 8 |
| 16 | Bots of one pure colour, without parts and names | their setup block was the last single player race's, with a car id and one colour written over it | C: the block is made from the car's record (`pur_net_bot_block`), S: one of the car's factory colours |
| 17 | Bots far slower or faster than the players | the server took the ladder by all members, police cars too | S: cars near the racers' (only police players: near what they can keep up with) |
| 18 | Names over the cars were not the lobby's, both players "Stig" in the tests' profile | the single player profile's name | C: the lobby's name in the race and in the results |
| 32 | Red dots ("no connection") beside the bots in the position panel of the player whose game drives them | the dot asks how late a car's packets are, and none come | C: green for a car driven here |
| 19 | A bot was a (police) player on the joiner's PC | the bot's block kept the class of what was there before | C: always class 2 |

### Crashes, losses, the lobby

| # | Seen | Cause | Fix |
|---|---|---|---|
| 29 | **Everybody's game stopped for good in the first second of a pursuit** (every time with four players, with two when their starts were more than 62 ms apart; the build of 2026-12-21 does it too) | a PC that starts later sees only the last state of the first police cars; two of them are let out on one road slice = on one spot; the collision (00497FC5) divides by their distance: positions NaN, sent on to the others, and 004A0CC7 looks for the road for ever | C: a police car let out goes to its packet's place at once; two cars on one spot are moved apart (`pair_nowhere`); a state with a place that is none is dropped (`place_ok`) |
| 20 | A joiner's game crashed after 2..3 minutes | the hooks' saved registers were shared by the game's threads | C: `_Thread_local`; a car's tasks change on the main thread only |
| 21 | Bots frozen or their results lost on the other PC | a socket of the game has 8 send buffers; the driver sends 13..20 packets in one go, the rest was dropped silently | C: 40 more per socket (00587950) |
| 22 | One broken message stopped the server for everybody | no guard | S: guarded handlers |
| 23 | More than 8 players on the whole server were refused | the limit of one game used for the server | S: 8 a game, 400 connections |
| 24 | A player who left while loading hung the others at the start | the barrier waited for its bot | S: the barrier counts who is there |
| 25 | JOIN on a running game: a text nobody understands, and out of the lobby | the refusal came as an error | S, C: STATUS column Open / Racing / Full; "Race in progress. Please wait a moment and join!" |
| 26 | The creator could start before a newcomer in a bot's old slot was ready; a refused Start said nothing | READY kept per slot | S: cleared; the chat says who is awaited |
| 27 | EJECT did nothing | not handled | S |
| 30 | A "create game" record cut short made a game nobody could be shown: no new player got into the lobby until the server's restart (a broken client only) | stored unchecked | S: dropped; chat lines are cut to one frame |
| 31 | The pursuit's plate at the bottom: its two rows lay on each other, "ALL SUSPECTS BUSTED" stuck out (single player too; the "24 hours" plate the same) | laid out for two fonts of the game, the browser has one there | C: rows and width by the text's real size |
| 34 | Both plates lay under the replay's bar after the race | the same place at the bottom | C: no plate in a replay or while the bar is there |
| 28 | With "'96 911 GT1 race version" nobody could get ready | a garage car of a PC profile with cars of other mods (ids 224, 227, 228: '96 GT1, '69 917, '87 Slantnose): the save holds the whole record, the browser version has neither their records nor their models; the game refuses READY to everybody while a member has a car the others do not know (and PLAY GAME in single player) | C: the car list steps over such cars to the next one (`pu_lobby.c` `sub_004f49f0`, `sub_004f4db0`); S: the chat says who has to pick another car |

### Two police players (user, the same day: "three of us at the start, one racer; there must be 3 racers driving away, always; then we caught him and the game goes on, but he just stands")

| # | Seen | Cause | Fix |
|---|---|---|---|
| 35 | Two police players had one racer to chase | the server filled up to three with bots, but the police players counted as racers | S: `botsTarget`: three racers always; a player in a racer's car is one of them, a police player is not |
| 1, 2, 8 | The race did not end with the last arrest | see above | |
| 36 | A police player could start in front of the racers or among them | the creator's dice for the start places know no police | S: `startGrid`: in a pursuit the racers in front by lot, the police players behind them; written over the places in the race setup (records 0247h) that everybody gets |
| 37 | The police car that waits "behind the grid" stood between two police players | 25 m behind the last racer | C: `RearPolice`: behind the last police player as well |
| 38 | The car of a player who left stood on the road for the rest of the race | nobody took it away | C: `cars_of_the_gone` (`pu_netrace.c`): a blinking ghost for 3 s, then off the road (+7F = 0, as the game does with traffic) |
| 39 | A racer's board counted a police player who had overtaken: "position 2/4" for the first racer, the police car "Leader" | places by the road (00415FC0) | C: `pu_ext.c` `pursuit_order`: the police players after the racers; a police player's own board stays in the road's order |

Not changed: clients log in 2..3 times before the lobby is up.

A police player can push another player's car (measured with `RAMTEST`, 114 km/h into the back of a car at 60): between two PCs it
does 84..87 km/h after 0.3 s, on one PC 93 at once. The game takes a fifth of the hit per solve when one of the cars is remote
(005B2694, 00496A5C), each PC moves its own car, and the other one's speed is that of its last packet (`sub_004980d0`).

## How it works now

- **Driver** (`runtime/pu_netrace.c` `find_driver`): the player with the lowest slot who is still in the race runs the bots and
  the police (`pu_net_driving`), everybody else shows them. A new driver takes over with `pur_net_take_over`.
- **State packet**, 24 bytes, the own car + the driver's bots, 4 a second: `[BE][C0|slot][flags: 1 wanted, 2 pursued,
  4 pulled over, 8 arrested, 10h from the driver][tickets][meter][level][evade progress][ticket limit][i32 result, -1 racing]
  [float laps][last event][roadblocks][u16 events][+B50][0 0 0]`. An older page ignores it (no such slot).
- **B7 results** that are no time: `400000h` arrested, `500000h` out, `600000h` the police won, `700000h` the police lost,
  each + `FFFFF - tick`.
- **Car state** (BE): header byte 2: bit 0 siren, bit 1 "slips valid", bit 2 police, bit 7 ghost; byte 3 front slip << 4 | rear.
- Old and new pages can race together: what an old page does not say is judged here as before. A new page on an old server is
  not meant to be: the byte that says "racing" is a letter of the game's name there. Server, wasm and pages go out together.
- The lobby: byte 37h of the server's game record = racing; `runtime/pu_lobby.c` draws the STATUS column and the window;
  `notice <text>` on the control line opens the same window.

`?env=`: `NET_SMOOTH=0`, `NET_RATE=8`, `NET_SLIP=0` (as before), `NETRACE_LOG=1`, `HPDUMP=<ticks>` (every car's state, both PCs, for
comparing), `HPDUMP_CI=1`, `RAMTEST=<tick>:<slice>:<gap>:<km/h in front>:<km/h behind>` (with HPDUMP: car 0 into car 1, `pu_probe.c`),
`PUR_<key>=<value>` (any setting of `pur_config.cpp`).

## Tests

- `node web/tools/lobby_test.mjs`: the server alone, 20 cases, 6 s.
- `node web/tools/online_test.mjs --mode 3 ...`: new options `--close H:25` (the tab closes), `--late 20` (a third player comes
  while the race runs), `--hide H:15:1000` (the tab goes to the background), `--env-J1 K=V` (one game's own setting, `+` = a space:
  `--players 4 --env-J1 NETTEST_CAR_J=cop+993`); `NETTEST_CAR=cop 993`,
  `NETTEST_CAR_J=cop 930`, `NETTEST_QUIT_H=45`, `NETTEST_AGAIN=1`; `--server-args "--net-sim 70,40,1"` (delay, jitter, stalls %).
  A crash of any game fails the test.
- Last round on the final build (Coastal, "24 hours" on its own track; no crash): both police, police + racer, two racers, a second race in the same game,
  the creator quits, the creator closes the tab, four players, 24 hours; both police with the normal arrest rules: racers on slices
  79/76/73, players 70/67, the waiting police car 65; three arrests, COPS WIN and the summary on both PCs. Single player: pursuit as
  a racer and as the police, a quick race.
