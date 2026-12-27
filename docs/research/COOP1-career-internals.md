# COOP1: what the career really does, and what stands in the way of a second human

Research 2026-12-25 for a co-op career: two players go through the career's tournaments together, separate from the
online lobby. Static analysis only (Ghidra decompile + disassembly of PORSCHE.EXE v3.5, `nfs5.trn` / `nfs5.trk` /
`nfs5.car`, our runtime and `web/online` at 105f345). No game was run, nothing was built or changed.

Marks: **[C]** confirmed by reading code or data, **[L]** likely (follows from what was read, one link not read or not
run), **[U]** unknown, needs the experiment named. "Confirmed" never means "seen in a running game" here.

Builds on ON2 (tournament data and code), ON1 (server), NET3, HPNET1. Corrections to ON2:

| ON2 says | Actually |
|---|---|
| `004DEDA0` loads, `004DE9B0` saves the profile | the other way round: **`004DEDA0` saves** ("Saving for %s"), **`004DE9B0` loads** [C] |
| events with traffic are #20/24/25/30/34 | those are table indexes; the event **ids are 40, 46, 47, 55, 59** [C] |

## 0. The answer in short

1. **Race: a network race (type 3) that borrows the tournament's data (option a).** It needs about 8 places taught
   about the career; option b (type 4 with a second car carried by the net layer) needs about 35, one of which is the
   whole exchange of cars. Section 3.
2. The partner's own career car, with its parts, colours, setup, wear and damage, **already fits the race start
   exchange**. The only reason damage does not arrive today is that the sender writes zeros for type 3. Section 4.
3. The stock career rules check neither year nor era when a tournament starts, and results can be applied to any
   event: different career points are a matter of our rules, not of the engine. Section 6.
4. The page's connection is alive in single player as well, and no career screen drops a session; only the main menu
   does. Partner search, invites and state can use the text control line on every screen. Section 7.
5. The real work: applying the result on both PCs exactly once, also after a break or a closed page (sections 5, 10).

## 1. The events

35 events in `nfs5.trn` (32 visible, 3 hidden prize races), 7 opponents each, 9 to 20 parts per opponent [C]. Same file
in the modded and clean installs. Tracks: laps none = point to point, `xN` = laps, `r` = reverse, MC = Monaco
(Monte Carlo) circuit. "Safe" = the safe-driving bonus per race. Minutes = driving time only, **estimated** from the
default records in `nfs5.trk` (no menus, no loading) [L]. Corrected 2026-12-25: the records are in 1/64 s, the first version
of this table took them for 1/100 s and was 1.56 times too short.

### Era events (cash and progress)

| id | Name | Cars allowed | Fee | Races | Race prize 1/2/3 + safe | Final prize 1/2/3 | Diff | Min |
|---|---|---|---|---|---|---|---|---|
| | **Classic, 1950** | | | | | | | |
| 1 | 356 Challenge | 10 | 0 | Normandie, Cote d'Azur | 4500/3500/3000 +750 | 5000/4000/3000 | 0 | 10.3 |
| 9 | 356 A Cup | 12 | 0 | Pyrenees, Normandie | 4750/3750/3250 +850 | 6000/5000/4000 | 0 | 10.0 |
| 13 | 356 B Endurance | 12 (to 1600cc) | 0 | Cote d'Azur, Pyrenees, Normandie r | 4750/3750/3250 +1000 | 10000/8000/7000 | 1 | 14.2 |
| 20 | 2000cc Challenge | 5 | 500 | Cote d'Azur, Pyrenees r, Normandie | 5000/4000/3250 +1250 | 11000/9000/8000 | 1 | 14.2 |
| 23 | 911 Cup | 4 | 1000 | Cote d'Azur r, Pyrenees, MC3 x2 | 6000/5000/4000 +1500 | 12000/10000/9000 | 1 | 12.5 |
| 31 | 550 A Trophy (hidden, prize car 168) | 1 | 0 | MC3 x5 | the car | | 1 | 10.6 |
| | **Golden, 1970** | | | | | | | |
| 2 | 914 Trophy | 3 | 3500 | Schwarzwald, Corsica | 7000/6000/5000 +1750 | 15000/11000/8000 | 1 | 6.7 |
| 4 | Mixed Class Challenge | 10 | 4000 | Zone Ind., MC1 x2, Pyrenees | 6000/5000/4000 +1000 | 20000/16000/13000 | 1 | 9.4 |
| 24 | 911 Non-Turbo Cup | 3 | 4500 | Cote d'Azur r, Schwarzwald, Corsica | 7500/6500/5500 +1250 | 22500/18500/15000 | 1 | 10.5 |
| 25 | Carrera RS 2.7 Challenge | 1 | 10000 | Normandie r, MC2 x2, Zone Ind., Pyrenees r | 8000/7000/6000 +1500 | 25000/21000/18000 | 1 | 13.4 |
| 26 | 944 Cup | 3 | 10000 | Pyrenees, Zone Ind., MC3 x2 r, Corsica r, Schwarzwald r | 8500/7500/6500 +1750 | 50000/45000/41000 | 1 | 16.4 |
| 27 | 911 Turbo Challenge | 2 | 20000 | Normandie, Zone Ind. r, Pyrenees, Schwarzwald | 15000/12000/10000 +2000 | 60000/48000/42000 | 2 | 14.5 |
| 32 | 935 Trophy (hidden, prize car 169) | 1 | 0 | MC2 x5 | the car | | 2 | 6.6 |
| | **Modern, 1989** | | | | | | | |
| 15 | Class 3 Trophy | 10 | 25000 | Auvergne, Alps | 40000/35000/31000 +5000 | 150000/120000/100000 | 2 | 7.5 |
| 16 | Class 2 Trophy | 15 | 30000 | Autobahn, MC5 x2, Schwarzwald r | 30000/24000/21000 +3500 | 175000/140000/120000 | 1 | 8.9 |
| 18 | Class 1 Trophy | 2 | 35000 | Zone Ind., Alps, MC4 x2, Autobahn | 30000/24000/21000 +4000 | 100000/80000/70000 | 1 | 12.5 |
| 28 | Boxster Challenge | 2 | 40000 | Auvergne, Normandie r, Corsica r, MC1 x2 r | 25000/21000/18000 +4500 | 125000/110000/90000 | 2 | 12.8 |
| 29 | 911 Anniversary Cup | 5 (996) | 45000 | Cote d'Azur, Zone Ind. r, Pyrenees, MC2 x2 r, Alps r | 30000/24000/21000 +5000 | 140000/120000/100000 | 2 | 15.0 |
| 30 | 2000 911 Turbo Challenge | 1 | 50000 | Normandie, Schwarzwald, Corsica, MC3 x2 r, Autobahn r, Auvergne r | 40000/35000/31000 +7500 | 200000/175000/150000 | 2 | 19.7 |
| 33 | GT1 Trophy (hidden, prize car 170) | 1 | 0 | MC5 x5 | the car | | 2 | 5.9 |

### Club events (repeatable)

The Classic club opens in the Golden era, the Golden club in the Modern era, the Modern club only when the career is over (13.1).

| id | Name | Cars allowed | Fee | Races | Race prize 1/2/3 + safe | Final prize 1/2/3 | Diff | Min |
|---|---|---|---|---|---|---|---|---|
| | **Classic club** | | | | | | | |
| 40 | 356 Challenge **(traffic: 8 cars, stock 4)** | 35 | 2000 | Schwarzwald, Corsica, Normandie r | 2000/1500/1400 | 20000/17000/15000 | 1 | 13.8 |
| 41 | Over the Mountain **(rally)** | 40 | 1000 | Pyrenees, Corsica, Cote d'Azur | none | 40000/35000/31000 | 2 | 11.9 |
| 42 | Classic 911 Cup | 4 | 2500 | MC1 x3, MC3 x3, MC2 x3 | 2400/2000/1600 | 30000/25000/22000 | 2 | 17.7 |
| 44 | European Rally **(rally)** | 40 | 4000 | Cote d'Azur r, Normandie r, Pyrenees r, Schwarzwald r, Corsica r, Zone Ind. r | none | 100000/80000/65000 | 2 | 26.9 |
| | **Golden club** | | | | | | | |
| 46 | 914 Challenge **(traffic: list)** | 3 | 3000 | Corsica, Alps, Schwarzwald | 4000/3500/3000 +1000 | 30000/25000/22000 | 1 | 11.4 |
| 47 | 944 Trophy **(traffic: list)** | 5 | 5000 | Schwarzwald, Zone Ind., Alps | 5000/4250/3750 +1250 | 80000/70000/60000 | 1 | 11.6 |
| 48 | Rally of Western Europe **(rally)** | 49 (pre-1980) | 38000 | Schwarzwald, Auvergne, Cote d'Azur r, Corsica, Normandie r, Autobahn, Pyrenees, Alps, Zone Ind. r | none | 400000/300000/250000 | 2 | 34.4 |
| 49 | 911 Carrera RS 2.7 Cup | 1 | 10000 | MC4 x3, Alps r, Pyrenees r, MC2 x3 r, Corsica r, MC5 x3 r | 4000/3500/3000 +1000 | 175000/150000/125000 | 2 | 24.2 |
| 53 | Hillclimb **(rally)** | 52 | 10000 | Normandie, Pyrenees, Alps | none | 40000/35000/32000 | 1 | 12.3 |
| 54 | Monte Carlo | 52 | 15000 | MC1 to MC5, x5 each | 7500/6000/5000 +500 | 70000/60000/50000 | 2 | 39.1 |
| | **Modern club** | | | | | | | |
| 55 | AWD Challenge **(traffic: list)** | 11 | 15000 | Schwarzwald, Alps r, Pyrenees r, Auvergne | 20000/17000/15000 +2000 | 100000/90000/80000 | 2 | 13.8 |
| 56 | Hillclimb **(rally)** | 80 (any) | 10000 | Normandie, Pyrenees, Alps | none | 90000/80000/70000 | 2 | 10.2 |
| 57 | Monte Carlo | 80 | 20000 | MC1 to MC5, x5 each | 28000/25000/22000 +2600 | 150000/130000/110000 | 2 | 33.0 |
| 58 | Rally of Europe **(rally)** | 80 | 25000 | Schwarzwald, Pyrenees, Cote d'Azur, Alps, Autobahn, Auvergne, Normandie, Corsica, Zone Ind. | none | 1000000/750000/650000 | 2 | 29.2 |
| 59 | Turbo Trophy **(traffic: list)** | 8 | 20000 | Cote d'Azur r, Zone Ind., Normandie r, Corsica | 28000/25000/22000 +2600 | 200000/175000/150000 | 2 | 12.5 |

### Totals (visible events)

| Group | Events | Races | Minutes (est.) | Fees | All final + race wins |
|---|---|---|---|---|---|
| Classic era | 5 | 13 + 1 prize race | 61 | 1 500 | 124 200 |
| Golden era | 6 | 21 + 1 | 72 | 52 000 | 414 500 |
| Modern era | 6 | 24 + 1 | 77 | 225 000 | 1 794 500 |
| Classic / Golden / Modern club | 4 / 6 / 5 | 15 / 29 / 25 | 70 / 133 / 98 | 9 500 / 81 000 / 90 000 | 203 200 / 898 750 / 1 903 400 |

So the era career alone is **17 events, 58 races, about 3.5 h of driving**; with clubs 32 events, 127 races, about
8.5 h. Typical event: 2 to 5 races, 7 to 16 minutes. For co-op this is good: one tournament is one sitting.

- Ranking: points `9 - place` (8 rows), or total time in the 6 rallies (ids 41, 44, 48, 53, 56, 58) [C].
- Cheapest allowed car: 11 000 (356) for event 1, about 12 000 for 914 events, 65 800 for 911 Turbo, 250 000 for the
  2000 911 Turbo (sold from 2000 only) [C data].

## 2. Race order and what is between races

- **The order really is free** [C]. The accessor `Tournament.RemainingTracks` (built at `004F9E25`, count callback
  `00505170`, on-set `00504F00`) lists only the races whose done byte (`+30`) is 0; the choice writes the race's real
  index to `00691E7C`. The player picks in `prerace.lay` ("Select track to display") or with the bottom bar's
  `TOURNREMAININC` / `TOURNREMAINDEC`. After a race `00503AD0` preselects the first undone one [C].
- Track, laps and direction of the race come through the same index (`004FC0B0` case 4); `00503940` copies event and
  race to `005DB76C` / `005DB768` at the start [C].
- The list position is "n-th undone race", so **co-op must send the race's real index**, not the list position.
- Start grid = current standing: `004ECF00` writes record `0x247` from `00503660` for type 4. Before race 1 the player
  is 8th, opponent k is k-th [C].
- Between races the player sees `tournament.lay` / `prerace.lay`: prizes, fee, restriction, difficulty, description,
  map, repair, garage, practice run, forfeit. **Standings are shown only on the result pages in the race** [C].

## 3. Network race that borrows the tournament (a), or tournament race with a second car (b)

### 3.1 Who reads the game type (race global `006573E8`, 82 references read)

"== 3" places that a race with a remote human needs (about 35) [C]:

| Area | Addresses |
|---|---|
| **The exchange of cars and settings at the start** | `004B4E14` (inside `004B4DA0`) |
| Start barrier, race clock, start and end of the network race | `00415352`, `00415C8D`, `00415CE8`, `004B6CD7`, `004B6E13`, `004B6ECD`, `004B6F73`, `004A45E8`, `004EDE20` |
| Finish: time sent, race waits for all, places by finish time | `00416370`, `004163FB`, `00417128`, `00426B50`, `0048D7F0` |
| Result and in-race tables fed from the members | `0042B279`, `0042B4D1`, `0042BFAE`, `0042C086`, `0042C144`, `0042C19D`, `0042C3F3` |
| Pause / ESC menu (no pause, no restart) | `004151F7`, `0041522D`, `0042646C`, `00426808` |
| Remote car physics (with COMM_MODE) | `00461F67`, `004639C2`, `00494833`, `0049F0D1` |
| Chat | `00424F7B`, `00425E02`, `0042D1EE` |
| Rubber band of the AI is off, camera, view | `0040BF47`, `0041397B`, `00414919`, `00414A0D`, `004105E0` |

"== 4" places (about 8) [C]:

| Place | What it does | In co-op |
|---|---|---|
| `00426C36` -> `00427660` | adds points, race prizes, safe bonus, total times to the standings globals | wanted, call it for our flag |
| `00426C90` | which result pages: type 4 = result table, era badge, standings, prizes; type 3 = place badge + table | wanted |
| `0042BD29` | the points column | wanted |
| `00426011` | Restart refused for types 2, 4, 10 | net has none already |
| `004A4B9D` | loading picture of the era | cosmetic |
| `0041D14A` | speech / music choice at the end [L] | cosmetic |
| `004D4989`, `004D3420` | FE after the race: which screens to push | wanted, from our hook |
| `004EDD00`, `004EDD40`, `004EDF00` | damage, wear, mileage, results into the profile | wanted, from our hook |

`COMM_MODE` (`00657404`, record `0x13`) = `(type == 3) ? 4 : 0`, written by `004EB470`; 42 readers. The "== 1" ones are
split-screen leftovers and do not matter. The "!= 0" ones send the own car's state (`0048EE11`), pull the remote cars
(`0049B9AB`) and switch the lockstep input off (`0048EB35`) [C]. It is a separate record, so it could be set in a
type 4 race too; that gives moving remote cars but none of the ~35 places above. That is why (b) is the expensive way.

`004EB470` also sets record `0x10` (race type `006573EC`): **2 for types 2 and 4, 0 for type 3**, and `00416AC0` treats
2 specially at the end of the race. Leave it 0 in co-op, as online does today (13.7).

### 3.2 What breaks each way

| Topic | (a) type 3 + career flag | (b) type 4 + net layer |
|---|---|---|
| Damage and wear into the race | records are zeros for type 3 -> build the stream as type 4 in the FE, then change the type | works |
| Damage and wear out | `004EDD00` / `004EDD40` run only for type 4 -> call them from our end-of-race hook | works |
| Damage switch | record `0x20` is the host's room option -> force it on | works |
| Standings pages | records `0xA8..0xF3` are applied by the network build **from each PC's own stream** -> each player keeps his own page [C] | works |
| Standings index | tables are indexed by the race's dense car index, own row by `0065741C` -> reorder on the way in and out | own index must be made != 0 for one of them |
| Safe-driving bonus | `00427660` is the writer (below); call it for our flag | works |
| Start grid `0x247` | not taken from the stream in a net race, the host rolls it -> the server overwrites it, as it does for pursuit | works for one human |
| Opponents' parts, colours, skill | every PC fills them from its own `nfs5.trn` | works on each PC, **but the AI would run twice** and drift apart |
| Opponents' movement | the "driver" PC drives and sends them, with hand-over (exists) | everything of `pu_net.c` would have to be re-based |
| Pause / restart / abort | network rules (exist) | ESC pauses one PC |
| Traffic | none, see section 8 | runs separately on each PC |
| Race end | waits for both, places from sent times (exist) | ends for each PC alone |

- **Safe-driving bonus** [C]: byte `005E778C + slot*0x258` := 1 when the sum of the car's 10 damage zones at the end is
  greater than at the start (`0060C9C8[i]`, taken by `00426A80`). No **new** damage = bonus, x1 / x0.5 / x0.25 for
  places 1 / 2 / 3. It is per race and per car, a battered car can still earn it.
- At the player's own finish `00416AC0` **estimates** the times of cars still on the road [C]. In a net race the result
  page of the first to finish is therefore preliminary; the money must come from the final order.

### 3.3 Shape of (a)

1. Both FEs build the setup stream with `DAT_00690AAC = 4` (`004ED5D0`): own `OwnedCars.Car`, real wear and damage,
   tournament block, opponents. The comms object must be hidden during this call, otherwise `004EDCD0` returns the
   room slot (or -1 outside a room) and the own records land in the wrong slot (section 7).
2. Rewrite: `0x30 = 3`, `0x13 = 4`, `0x10 = 0`, number of humans, own car -> room slot, the opponents to indexes from 8 up,
   `0x20` = on.
3. The network build does the rest: settings from the host, own car sent, **AI cars from the host** (it natively sends
   per-car records with index > 7 and renumbers them behind the humans) [C]. Or each PC fills the opponents itself from
   the event, as `pur_net_bot_block` does today for bots; then nothing has to be sent.
4. After the race, in a hook on `004EDE20`: reorder the roster `005E75A0` (0x258 per car) so that the own car is row 0
   and the partner takes the row of the opponent he replaced, set the type back to 4, let the stock code write damage,
   money, standings, progress.

**Eight cars** is a fixed limit of the results table (`00503960`, `00503AD0`, 8 rows, points `9 - place`) [C]: co-op =
**2 humans + 6 of the event's 7 opponents**. This also fits the server's 8 slots.

## 4. The partner's career car over the network

| Data | Written by `004EEDA0` | Sent today | Used for the remote car |
|---|---|---|---|
| Model, names, number, trim | always | yes | yes [C] |
| 4 colours `0x149` | always | yes | yes [C] |
| **20 part ids `0x14B`** (rims and visual parts are ordinary part ids since PARTS1) | always, also for type 3 | yes | **yes** [C]: `0049C4C0` loads the parts of every car from its own block, `0049CB50` changes its specs by them |
| Tyres, suspension, gears `0x227..0x238` | always | yes | same block [L] |
| **Part wear `0x14C`** and **10 damage zones `0x14D`** | **zeros for types 0, 1, 2, 3, 9**; real for 4 to 8, 10, 11 | yes, as zeros | **yes** [C]: `00410730` copies both from each car's block when the car is set up |
| Damage during the race | - | **never** | each PC computes its own from the contacts it sees |

- So the answer to "are parts and damage of the partner's car sent and applied" is: parts, colours, rims and setup yes;
  damage and wear as soon as the sender's stream is built as type 4. No new network format is needed. Visible dents at
  the start are [U] (E2).
- A part id that the other PC does not know is skipped with a log line ("Part %d not found"), it does not crash [C].
- Lists: career uses `OwnedCars.Car`; the online lobby uses `zMergedList.Car` (owned cars first, then all stock cars and
  the bonus garage). For an owned car both return the same car object [C].

## 5. Damage, repair, money, quitting

- **What stays** [C]: 10 damage zones, wear of each fitted part (`+164`), mileage `+698` (+3000 per finished race), wins
  `+69C`. Written by `004EDD40` for the **own** car only. `+69C` counts whenever any car of the race is first (stock
  quirk).
- **Repair** `00518880`: part price (with the yearly factor of `005BA4A4`) x damage % x 2 [L, ECON1 measured the same rule].
- **Damage never blocks a start.** The last car cannot be sold (`0050FCB0`) [C].
- **Quitting a race** [C]: `004EDD40` runs before the abort check in `004EDF00`, so a race that was quit **keeps the
  damage, but is not counted, costs no fee and no points and can be run again without limit** (it also moves the used market and
  the offers, 13.1)**.** The stock game does let a
  player rerun a losing race; the only price is the car's condition. Restart in the race is refused.
- **Forfeit** (`00503E40`) loses the fee and all results. An era event ended worse than 3rd: results cleared, fee due
  again, but the final prize of places 4 to 8 is paid [C].
- **Being stuck without money**: Classic events 1, 9 and 13 cost nothing, start cash 11 000 = the price of the cheapest
  allowed car. In later eras the cheapest fee is 3500 / 25 000 (clubs from 1000). Stuck = one car, cash below every
  offered fee; possible on paper, hard to reach since every unfinished event can be rerun for prize money [L].
- **Fairness with two players.** Contacts are seen differently on the two PCs, so one contact can damage one car and not
  the other; that already is so online and is acceptable for co-op [L]. The free rerun is the point to decide: when one
  player leaves, does the other lose the race he was winning? Proposal: the race counts for the one who finished
  (section 10), and a rerun needs both to agree.

## 6. Two players at different career points

What the game checks when a tournament starts (`004D5730`, type 4) [C]:

| Check | Dialog |
|---|---|
| the chosen owned car is in the event's list (`00504A70`) | `0x32D` |
| no other tournament is half done (`00504B60`; "yes" clears it) | 858 |
| cash >= fee, only when no race is done yet | 857 |

**No check of year or era.** Only the screens limit the choice: the current era, never an earlier one, and none at all once
the career is over (13.1).

What `00503AD0` does at the end of an event, by the state of the profile [C]:

| Case | Effect |
|---|---|
| Era event, place 1 to 3, first time | count +1, money, **the year moves one step** (`005B8670`), even if the event is of another era |
| Era event done before | count +1, money, no year step |
| Era event, place 4 or worse | final prize of that place paid, results cleared, not counted |
| Club event | count +1 whatever the place, money, results cleared |
| All visible events of the current era done | next era, prize-car screens |

So for a player who finishes an event **ahead of** his career the stock code would push his year forward out of order.
Choices, all feasible:

| Rule | Work | Note |
|---|---|---|
| Money only, no progress | S | `00505740` / `005057A0` / `00505770` without `00503AD0` |
| Keep the result for later: applied when his career reaches the event | S/M | list on the server or in the profile; apply on an FE frame, as `career_apply` does |
| Full stock result only if the event is of his era and he owns a car | S | exactly the solo rule, simplest to explain |

`career_apply` (nettest.c, from the first try) already applies a result from a server line: finds the event by id, refuses
a later era, pays the fee, writes places (`00503960`), money, progress, restores the player's own event and saves. It has
**no** damage, mileage, safe bonus, used-car refresh (`004F7DB0`) or car check [C].

**A guest in a borrowed car** is feasible [C for the parts, L for the whole]: the prize-car race (type 10) already builds
a car object from a car id outside the garage (`004EE3B0`), drives it and throws it away. For a guest: build it from a
stock car of the event's list or from the host's car records, and skip `004EDD40` and the mileage. Nothing enters his
garage. S/M.

## 7. Staying connected outside the lobby

- `0048E9C0` is the function that drops the session. Callers: the lobby screens on their own errors and joins, the server
  list screen's end, `0048D8A0` (kick), program exit, "leave" in the race, and **the constructor of the main menu
  (`0050FF40`, `ID_MAINSCREEN` = `gamesetup.lay`; also `audio.lay`), always** [C].
- **No career screen drops it** (tournament, prerace, garage, repair, parts, paint, dealer, used cars, prize screens) [C].
  Network processing is a timer (`0048EE90`), not tied to a screen. Holding a session through the career therefore needs
  nothing but care with the main menu (E3).
- In a room, every change of screen sends READY = 0 (`004D2100`, `004D23F0`) [C].
- After a type 3 race the FE goes back to the lobby screens; after type 4 to tournament / prerace (or VictoryRoom and
  endofera). The names are pushed by `004D5BE0`, so our hook can choose [C]. Whether building the main menu object is
  avoided on that way is [L] (E3).
- **Danger found**: `004EDCD0` returns the own room slot whenever there is a session, whatever the game type, and **-1
  when signed on without a room**. A solo race or practice run started then writes the own car's records to slot -1 [L].
  Must be guarded before any session is kept alive in the career.

**Two layers, not one long session.** The page's WebSocket is up in single player too, reconnects by itself and knows the
account; the text control line (UDP 9443, `online_ctl_send` / `online_ctl_recv`, polled every FE frame) works on every
screen [C]. Today the server drops lines from a page that has no lobby client and does not hold a place for it (`vnet.mjs`
onFrame / away, `control()` wants a client in the lobby). With that changed (S/M):

| Phase | Channel |
|---|---|
| find a partner, invite, accept, chosen event and race, "I am in the garage", ready | control line, any career screen |
| from "both ready" to the end of the race | a hidden room: created, joined and started by code (nettest.c already automates sign-on, create, join, ready) |

**Where to show it** (existing controls only):

| Screen | Place |
|---|---|
| `tournament.lay` | free row under "garage..." (button at 109,68; about 65,89): "find a partner..." |
| `prerace.lay` | beside practice run (101,71) / repair (377,71) / forfeit (50,95): partner's line and state; PLAYGAME becomes "ready" |
| garage, repair, parts | one text line, as `pu_lobby.c` draws its notices |
| invite | yes/no dialog `00513920`, message box `00513440` |
| own new screen (partner list) | the mod layer already adds whole screens (HotPursuit.lay, Endurance.lay, `tools/lobby_layouts.py`) and texts (`004E06D0`) |

## 8. Events with traffic (ids 40, 46, 47, 55, 59, all club)

A network race has no traffic by default (`004FC0B0` case 3) [C]. When it runs, each PC runs its own (39 of 67 crashes on
one PC only, NET3).

| Way | Effort |
|---|---|
| leave these 5 events out of co-op | none |
| run them without traffic (or say so on the screen) | S |
| synced traffic: the driver PC sends the cars, as the police cars are sent (`pur_net_pursuit.cpp`) | M/L |

No era event has traffic, so **the whole career from 1950 to 2000 can be done in co-op without solving this.**

## 9. End of an era

- The last race of an era sets `00691E81`; the FE then shows VictoryRoom (prize car, practice run, info, decline) and
  endofera (era movie, a local file) [C].
- Prize-car race = type 10: a hidden event, **one human against 7 AI in the loaned car**; own place 1 adds the car to the
  garage (`00502270`) [C]. Everything is local.
- The era moves only when all visible era events of **that profile** are done, so two players reach it at different
  times unless they started together.
- Cheapest: the prize race stays solo; each plays his own when his era ends, the partner's line says "in the prize
  race" (nothing to build). Together: only one could win by the stock rule; "both get the car if one of you wins" is a
  rule of ours on the same base as any co-op race (S on top of the rest).

## 10. When the profile is saved

Save points [C]: end of the FE = **every race start**, after the fee was taken and before the setup is built
(`004D52EA`); new player, switching players, "load game"; ours: leaving options, camera pick. After a race the FE loads
the profile from disk (`004D3B59`) and then `004EDD00` applies the results **in memory only**.

| The page closes... | Solo career today |
|---|---|
| in race 2 of 5 | back to the start of race 2: race 1 with its money, damage and the fee is kept, race 2 can be run again |
| in the garage after race 2 | **race 2, repairs and purchases are lost** |

For co-op this means the two copies can disagree (one has race 2, the other not). Needed:

1. save right after a co-op result is applied (`career_apply` already does) - S;
2. the server keeps a small record per co-op event: event id, accounts, race index, places, times. On the next contact a
   player who lacks a race gets it applied once; the number of the applied race must be in the profile so that it is not
   paid twice - M;
3. breaks in the race: the server keeps a place 30 s (20 s while loading) and survives its own restart [C]. If the
   partner does not come back, a bot takes over his car (exists for online games) and he gets the place with which that
   car finishes, or last. Which of the two is a decision, not a technical limit.

## 11. Obstacles and effort

| # | Work | Effort |
|---|---|---|
| 1 | FE stream built as type 4 and rewritten to a net race; career flag at the ~8 "== 4" places | M |
| 2 | End of the race: reorder the roster, stock code writes damage / money / standings / progress, final order from the server | M |
| 3 | Partner service over the control line: tab without a lobby client, search, invite, state, race index | M |
| 4 | Hidden room: create, join, start, return to the career screens | M |
| 5 | Record per event on the server, apply exactly once after a break or a closed page | M |
| 6 | Opponents (parts, colour, skill x race factor) from `nfs5.trn` on every PC | S/M |
| 7 | Button, partner's line, invite dialog, partner list | S/M |
| 8 | Different career points: chosen rule, borrowed car | S/M |
| 9 | Grid by standing (server overwrites the grid, as for pursuit) | S |
| 10 | Guard of the own slot (-1) for solo races while a session exists | S |
| 11 | Traffic: left out S, synced M/L; prize race: solo, nothing | |

Cheaper than one would think: the opponents need no transfer (same `nfs5.trn` everywhere); each PC keeps its own
standings block in a net race; the partner's tuned and damaged car fits the present exchange; the connection already
lives in single player; the stock save makes a race start a safe point; `tournament.mjs` (points, rally, standings) and
`career_apply` exist and are tested.

## 12. Experiments needed first

| # | Experiment | Settles |
|---|---|---|
| E1 | two local games, type 3 race from a rewritten type 4 stream of event 1 | does it build; do the standings and prize pages draw when the own index is not 0; is `006573EC` = 2 harmful |
| E2 | host with a tuned and damaged owned car, log the car's parts, wear and zones on the other PC | section 4; visible dents |
| E3 | signed on (without and with a room) through tournament, garage, repair, dealer and back; then a practice run | sessions survive; the slot -1 danger |
| E4 | hook on `004EDE20` with a reordered roster, compared with the same places in a solo race; then close the page in race 2 | money, year, damage, save |
| E5 | lap times of the event's opponents in a net race against solo | the rubber band is off in a net race (`0040BF47`): it only slows leaders, so they can only be faster (13.2) |

E1 and E4 decide whether option (a) holds; do them before any screen is drawn.

## 13. Second pass: the rest of the career's rules

2026-12-25, static reading only, same marks. Sections 1 to 12 were corrected where this pass found them wrong (list at the
end, 13.7). Ticks are 1/64 s.

### 13.1 Start and calendar (A)

**New career**

| Fact | Mark, place |
|---|---|
| Start cash 11 000, once, for everybody. No cash per era, no choice of the era: a career always starts in Classic, 1950 | [C] `00501340`, `00502FF0` |
| Year and era move only at the end of an event (`00503AD0`). `00504170` sets a year directly; only debug buttons that no screen has call it | [C] |
| Without a car: practice run, repair and the car row are off; "forfeit" is off until a race is done; garage and race info work | [C] `00505D50` |
| RACE has **no** check for an empty garage: `004D5730` reads the id of a car that is not there (`004F5980` returns 0). In our port probably the dialog "Your car does not meet the restrictions", on Windows perhaps a crash. Practice run does check | code [C], result [L], X1 |
| Our new-profile question (`runtime/pu_demo.c`, DEMO1). "Yes" = year 2000, all 17 era events and 3 prize races won, career over, 2 000 000 cash, 22 tuned cars. **Such a player sees only the three clubs, never an era event** | [C] |

**What moves when the year steps** (only at the first top-3 finish of an era event)

| Thing | Rule | Mark |
|---|---|---|
| Year | next of 1950, 56, 60, 65, 69, 70, 73, 75, 78, 82, 88, 89, 93, 96, 97, 99, 2000: 16 steps for 17 events, so **the year is a counter of era events won**, not a date in the data | [C] `005B8670` |
| New cars | shown while first year <= year <= last year | [C] `004F3E40` |
| New price, value of owned cars | each car's own yearly curve (old cars can rise: collectors) | [C] `004EE220`, `004F8E50` |
| Parts | a part is on sale from its first year on and never leaves; its price grows by a yearly table; repair prices grow with it | [C] `00517D10`, `00518880` |
| Era | moves when every visible event of the current era has been won once | [C] |

**After every career race, also one that was quit** (`004EDD00` -> `004F7DB0`) [C]: used cars leave and arrive (25 at most),
their prices are set again, **offers for the player's own cars are rolled**. The dice start from the PC's clock, so two
players never have the same market. An offer is a yes/no window on tournament and race info and blocks every button there;
"yes" sells the car at once, also in the middle of an event.

**When lists open** [C] (`00506AA0`, `005053C0`, `004FD1A0`)

| Era of the profile | It can open |
|---|---|
| Classic | Classic events |
| Golden | Golden events, Classic club |
| Modern | Modern events, Classic club, Golden club |
| career over | the three clubs only; **the era events are gone from the screens for good** |

- An era event of an earlier era can never be opened again. A won event of the **current** era stays and can be driven again
  (fee, money, no year step).
- "Times completed" (`+D3C`): era event = number of top-3 finishes; club event = number of complete runs, whatever the place.
- Hidden trophies are reached only through the prize-car screen, once (13.2, 12).
- After the last Modern event [C]: "career over" is set, era Modern and year 2000 stay, prize-car screen, era movie. No
  credits (a button in the main menu), no year after 2000.

### 13.2 The race (B)

**5 Police.** None in a career race: the police switch is written only for the Factory Driver and by a cheat in Quick Race.
The text about "police keeping a watchful eye" has nothing behind it [C].

**6 Rallies.** An ordinary race: all eight start together, no gaps [C]. Only the standing differs: sum of the times, then
money. The stock rally has no "did not finish": the race ends only with the player's finish, or it is quit and does not
count [C]. Cars still on the road get the estimated time (below).

**7 Points, ties, end of the race**

| Fact | Mark |
|---|---|
| Order of the overall standing: points, then **money won in the event (prizes + safe bonus)**, then total time, then the lower row, i.e. the player himself. Rally: total time, then money, then the lower row | [C] `00502880` |
| No time limit, neither after the winner nor for the last car | [C] `00417010` |
| The race ends 5 s after the player's finish (up to 10 s, depending on the camera); then the others' times are estimated: time so far / part of the race driven. Their **places** are the order on the road at that moment | [C] `00417010`, `00416AC0` |
| The estimate uses the moment a car last moved on, so a car that stood still gets too good a time | [L] |
| Damage stops counting at the own finish line | [C] `00494500` |
| **The final prize is paid for every place 1 to 8** (event 20: 4th gets 7 000), also when the event is not passed and its results are cleared | [C] `004EE059` |
| A stuck car, AI or player, is put back on the road after about 5 s | [C] `0040F740`, GHOST1; that it covers every case [L] |

**8 The AI**

The same seven drivers in all 35 events [C] (`nfs5.trn`, `nfs5.per`):

| Driver | Skill | Row | Driver | Skill | Row |
|---|---|---|---|---|---|
| **Dylan** (31) | 0.99, no spread | 1 | Leadfoot (35) | 0.81 | 5 |
| Parise (32) | 0.96 | 2 | Amazon (36) | 0.76 | 6 |
| Steele (33) | 0.92 | 3 | **Backlash** (37) | 0.71 | 7 |
| Wingnut (34) | 0.88 | 4 | | | |

Six club events (48, 55 to 59) seat them differently; Dylan is in row 3 in 56, 4 in 57, 6 in 58, 2 in 59: choose the driver by id,
not by row. In era events
all drive the same or nearly the same car, so the skill decides [L]; in the mixed clubs the car may weigh more [U, X4].

| Fact | Mark |
|---|---|
| Race factor (`+2C`, 0.45 to 1.0) x skill; it grows from event to event | [C] `004EBDA0` |
| Difficulty of the event: 0 beginner, 1 advanced, 2 expert; the player's own difficulty setting is not used | [C] `004EB644` |
| **Rubber band: it only holds back opponents that are AHEAD of the player**: more than 7 % of a lap (advanced) or 3 % (expert) ahead = 2 % or 5 % slower; beginner none. Nobody behind is made faster. It works only while the player keeps a normal pace | [C] `0040BF47`, `005CC378` |
| In a network race it is off, so on advanced and expert the leaders run away further than in solo | [C]; how much [U, E5] |
| It measures against car 0. In a network race car 0 is the creator, so it would have to measure against the better human | [C] |
| In the first 23 s of driving opponents ahead of the player are pushed on (up to +0.2 per car behind them), **only with exactly one human** | code [C] `0040AEF0`; the effect [L] |
| The AI knows nothing about the player's car, class or value | [C] |
| Opponents are built new for every race: no wear, no damage carried over. Damage in the race slows an opponent (front 100 % = 60 % speed) | [C] `004EBDA0`, `0040BACE` |

**9 Weather and time of day.** Fixed per track, nothing is rolled, the same on two PCs [C].

**10 Damage and driving** [C] (`004938A0`..`00493B30`, `0049E440`, `0049F160`, `004A1BC0`)

| Damaged part | Effect at 100 % |
|---|---|
| Engine | power -33 %, misfires more and more often |
| Brakes, tyres, bumpers (downforce) | -50 % |
| Gearbox | -50 % drive, longer shifts [L] |

- A zone keeps the **harder** hit, hits do not add up; the zones beside it rise to about the middle of their neighbours.
- A car never becomes undrivable and never drops out. Wear plus new hits can go over 100 for a while [L].
- R: back on the road, free, no damage, no time added; from 5 s after the start, below a speed limit, every 2.5 s, not after
  the finish; upside down the same. Our ghost of 3 s applies in the career too (GHOST1).

**11 What a race writes**

| | Career race | Practice run | Network race today |
|---|---|---|---|
| Track record (8 per track, name and car; **one table for all cars and directions**, per profile): total time on point to point, best lap on circuits | yes, not when quit | yes | **no** |
| Mileage +3000 | yes, not when quit | no | no |
| Wins +1 (counts every finished race, not only won ones) | yes | no | no |
| Damage, wear | yes, also when quit | no | no |
| Money, points, market | yes (market also when quit) | no | no |

All [C] (`004EDF00`, `004EDD40`, `004FAFC0`). There are no other statistics in the profile.

**12 Prize-car race** [C] (`00506B60`, `004D4776`, `004EDF00`)
1. The last event of an era ends in the top 3 -> prize-car screen + era movie.
2. Buttons: RACE (type 10), practice run (type 11, as often as one likes, comes back to this screen), info, decline.
3. After the race, **won, lost or quit, the game goes to the tournament screen; the prize car is not offered again.** One try.
4. Loaned car, no fee, no damage kept. A win puts a new car of that type into the garage.

### 13.3 Between the races (C)

| # | Answer | Mark |
|---|---|---|
| 13 | The car may be changed before every race of an event; it is checked at every start. Parts, setup, paint: free, no rule about parts in any event | [C] `00504A70`, `004D59F3` |
| 13 | The setup belongs to the **car** (`+6D0..+710`), not to the track; tyres are ordinary parts (slicks, rain, all season...) changed in the garage | [C] |
| 14 | Only the **last** car cannot be sold. The only allowed car can go in the middle of an event; the event stays half done: buy another one or forfeit | [C] `0050FCB0` |
| 15 | Value = base price x year curve; mileage: 10 000 = -10 %, 15 000 = -15 %, 20 000 = -25 %, more = -30 % (a race is 3 000); +1 % per "win"; parts at their worth less damage; never under 5 % | [C] `004F8E50` |
| 16 | Practice run: no fee, damage, mileage, money, no opponents; it **does** write track records, and it **does ask the "unfinished tournament" question**, where "yes" clears the other event | [C] `004D5AA3` |
| 17 | Money in: race prize, safe bonus, final prize, sale of a car (offer), sale of parts. Money out: entry fee, new car, used car, parts, repairs. Plus one cheat | [C] callers of `005012E0`, writers of `00691D90` |
| 17 | No interest, insurance, loan or running cost; cash has no floor of its own, each purchase checks first. At most 80 cars | [C] |

### 13.4 Our own additions (D)

| # | Answer | Mark |
|---|---|---|
| 18 | NP1 changes opponents in **eight club events, 12 seats**: 48 (Parise 959), 53 (Wingnut 959), 54 (Leadfoot 959), 55 (Leadfoot 959), 56 (Steele 928, Parise GT3), 57 (Leadfoot GT2, Parise 928), 58 (Backlash 959, Steele GT3), 59 (Steele 959, Amazon GT2). Drivers stay, cars change | [C] `runtime/pu_career.c` |
| 18 | The same for old and new profiles: every profile carries its **own copy** of the whole table, and ours patches it at each load. Two players on the live site have the same seven opponents; not with `CAREER_CARS=0` or an edited save | [C] |
| 18 | TRAFFIC2: event 40 has 8 traffic cars (stock 4), the other four their lists. ECON1: no profit from repair and sale; offers capped at the value. PARTS1: rims and body parts are ordinary part ids. CARS1: 16 cars in a race, but the result table keeps 8 rows | [C] |
| 19 | A result reaches the disk only at the **next save** (next race start, leaving options, camera pick), the cloud 3 s after that | [C] section 10, `sync.ts` |
| 19 | **Second device open at the same time: its next save replaces the cloud's version** ("the save made just now is the newer one"); a co-op result applied on the other device survives only in a cloud backup | [C] `sync.ts` pushOnce |
| 19 | **Second tab: not synced, but it plays in the same save folder**; the tab that saves last wins | [C] `main.ts` |
| 20 | On the live site all pages have the same cars. With local add-ons or an old page a car can be missing: the stock start refuses ("%s selected the %s. You will need to download this car to Race") | [C] `004D5892` |
| 21 | Solo uses the profile name (also the file name), online the online name (`00691DE8`). Nothing compares names: tables go by row, so equal names or a player called "Dylan" are only confusing, never wrong | [C] |

### 13.5 Two careers in one race (E)

**22 Two standings.** Facts that make it simple [C]: every race of an event is stored on its own with 8 places and 8 times;
the order of the races is free; the standing is always counted anew from the races that are done. So a table is complete as
soon as every race that is written has all 8 rows, whoever sat in them.

**Seat rule:** *the partner sits in the seat of opponent X, the same X on both PCs. In my table I am row 0 and row X takes the
partner's results in the races he drives and X's own in the others; in his table he is row 0 and I am row X.* Tested with the stock
sort (points, money, time, row):

| Case | My table | Partner's table | Verdict |
|---|---|---|---|
| (a) together from start to end | complete | the same one with rows 0 and X swapped | one order for both; only one is 1st |
| (b) he joins at race 2 of 3 | race 1 with X, races 2-3 with him | races 2-3 done, **race 1 still open**, he drives it later alone or with somebody else | sound. Example: 22 points = 2nd for me, 20 = 2nd for him |
| (c) he leaves after race 2 | race 3 with X again | race 3 still open | sound. Example 2nd and 3rd |
| (d) different races done before | only races open **in both** tables may count for both | the same | sound. Example 2nd and 1st. A race that is done in one table must not be written there again: it would be overwritten and paid twice |
| (e) X has points already | row X = X's points + the partner's | not touched | costs the partner nothing (his own table counts for him); I meet a row that may be stronger than either alone |

- Both can be 1st in (b) to (d), because the tables hold different races. That is right: each has his own tournament.
- In (a) both see themselves 1st in one case: **1st + 2nd against 2nd + 1st** gives equal points and prizes, and then the safe
  bonus decides, which each PC knows only for its own car. Send the bonus flag with the result.
- A rally with a partner who left: his row needs a time. The time of the bot that finishes for him is best; last + 10 minutes also works.
- **Grid**: stock = own standing, before race 1 opponent k starts k-th and the player 8th. Taken literally the partner in
  Dylan's seat would start **1st** and I 8th. Rule: humans start by their own standing in their own table, both at the back
  before their first race; the opponents fill the rest in the order of the table of the one who opened the event.

**Which opponent gives up the seat** (small model on the skills, three races, 4000 runs, [L]):

| Level of the two | Top 3 alone | Dylan out: each / both | Backlash out: each / both |
|---|---|---|---|
| as good as Parise (0.96) | 85 % | 87 % / 74 % | 64 % / 32 % |
| between Steele and Wingnut (0.90) | 33 % | 52 % / 17 % | 26 % / 2 % |
| 0.96 and 0.84 | 86 % and 3 % | 98 % and 2 % | 85 % and 0 % |

So **Dylan, by driver id.** With Backlash out co-op is harder than solo, since a strong human replaces the one who is always last.

**Other rule, for comparison:** the partner is on the road but does **not count** in my table (places counted among me and the event's
opponents). Then nobody can take a place from the other and cases (a) to (e) disappear: 85 % each, 75 % both. Price: the place in the race and
in the table differ, two first prizes for one race, and 9 cars (the server has 8 seats) or an empty row.

**23 One unfinished tournament.** Only a check: the data hold any number of half-done events [C]. What breaks with two:
every start **or practice run** of another event asks the question, and "yes" clears **all** other half-done events, fee included
(`00504BD0`). An event of an era that the profile cannot open yet would sit there unseen and be wiped the same way.
So: keep the stock rule (one at a time, joining asks the same question), and never write races of a not-reached event into
the profile; keep them on the server.

**24 Where two PCs can disagree at the end**

| What | Why | Who decides |
|---|---|---|
| Own finish time | each sees the other late | the car's owner (so since HPNET1) [C] |
| Times and places of the opponents | the AI runs on one PC | the PC that drives them; after a change of driver the new one |
| Opponents not finished when both humans are | the stock estimate differs per PC | the driver PC estimates once and sends the table |
| Final order of 8 | built from the above | the server, one list for both |
| Damage of a car | contacts are seen differently | the owner's PC, for its own car only |
| Safe bonus | from the damage | the owner; the flag goes with the result |
| "Finished" or "left" | the line breaks at the finish | the server: a finish time that arrived counts |
| Was the result applied | a page closed, an older save came back | a number in the profile against the server's list (13.6) |
| Which race, laps, direction | two career screens | the race index of the one who opened the event, checked by the other |
| Opponents' cars and table | old page, edited save | compare a checksum of the event before the start |
| Fee, allowed car, cash | something was bought or sold after "ready" | each PC for itself, once more at the start; a change takes "ready" back |

No limit exists for a partner who stands still or left his chair: a network race waits for every human [C]. A co-op rule is needed.

### 13.6 Completeness check (F)

**Save file, section by section** (`004DEDA0` / `004DE9B0`)

| Section | Content | What co-op has to say |
|---|---|---|
| Missions | Factory Driver progress; it gives prize cars too | nothing; an invitation must not reach a player in a mission |
| PartsMarket | used parts on sale | own per player |
| Tournament | year, era, event, next race, "career over", table of 35 events | 13.5; **2 unused bytes per event at `+D3E`** (zero in the file, no code reads them) could hold "last co-op result applied" [L] |
| PlayerInfo | cars with parts, wear, damage, setup, mileage, wins; cash; portrait number; profile and online name; first-visit flags; 8 own paint colours | borrowed car stays out; the rest as solo |
| TrackRecords | 8 per track | does a co-op race write a record? (stock career: yes) |
| UsedCarMarket | other people's cars, market year | must be refreshed once per finished co-op race, as solo |
| Personalities, Knockout, CDPlayer | quick race drivers, knockout, music | nothing |
| Settings | ABS, traction help, automatic gears, open roof, damage, difficulty, controls | aids stay each player's own; damage always on; difficulty from the event |

**Commands of the career screens**

| Command (screen) | What a rule must say |
|---|---|
| RACE on *evolution* (not only on race info) | starts the first open race without showing it: must become "ready" there too |
| event type / event / track rows | browsing changes the current event: does it end the partnership or only hide it? |
| after a win the game itself jumps to the next open event (`00503AD0`) | the two then stand on different events; "again together?" has to name the event |
| forfeit | clears the own table only; the partner goes on with X back in the seat |
| car row, sell, "yes" to an offer, buy, parts, paint, setup, repair | allowed until the start; each takes "ready" back |
| offer window | blocks all buttons; an invitation must wait until it is closed, and the other way round |
| practice run, test drives (setup, dealer, used cars, oval) | the player is away: "ready" off, no start while he drives; it must not touch the session (section 7, slot -1) |
| QUIT, back to the main menu, load game, other player | ends the partnership for this profile; a result must be bound to profile **and** account |
| reset records | nothing |
| Settings in the race (pause) | a network race has no pause: a solo player who gets a partner loses it from the next race on |
| typed cheats (993 for all, rally rules, heavy cars, cash) | most enter the race data: refuse co-op while one is on |
| Mods window, traffic | looks only [L]; no rule |

**Found on the way, not in the questions**

1. **Money hole.** "Not-reached event = money at once" together with "borrowed car, prize yes": a new player (11 000) can pay the
   10 000 of the Modern Hillclimb (56) and gets 90 000 for winning and **20 000 even for the last place**; the Rally of Europe
   (fee 25 000) pays 1 000 000 for the first and 100 000 for the last. The whole Classic era pays 124 200.
2. Results marked early would also confuse the prize car: `00504800` gives the car of the **latest** era whose events are all
   won, not of the one just finished [C]. Marking only when the career gets there avoids it.
3. A player in the demo profile or with the career over can join an era event but can never open one.
4. The prize race is a single try; an invitation or a lost connection in that moment must not cost it.

### 13.7 Corrections to sections 1 to 12, and experiments

| Section | Was | Is |
|---|---|---|
| 1 | event 40: 4 traffic cars | 8 in our build (TRAFFIC2), 4 in the stock game |
| 1 | clubs only called "repeatable" | they open one era later, the Modern club only after the career |
| 5, 6 | event worse than 3rd: results cleared | also: the final prize of places 4 to 8 is paid |
| 5 | a quit race costs only the damage | it also moves the used market and the offers |
| 3.1, 12 | `006573EC` 2 or 0: unknown | in the places read, 2 matters only in `00416AC0`; 0 also loads a value per car from `tuning.bin` into `00657410`, reader not found. 0 is what online uses today |
| 12 (E5) | opponents may be stronger or weaker | the rubber band only slows leaders, so without it they can only be faster ahead |

| # | Short experiment | Settles |
|---|---|---|
| X1 | new profile, RACE at once | what an empty garage does |
| X2 | event 1 to the end in 4th place, cash before and after | final prize for places 4 to 8 |
| X3 | a career race against a network race with the same event, AI drives the player, 5 runs each | rubber band and start push in numbers (with E5) |
| X4 | ten races of a mixed club event with the AI at the wheel | is Dylan the strongest there too |
| X5 | the same profile open on two devices, a race on each | the overwritten result of 13.4, 19 |
