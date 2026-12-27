# RFG1: Reforged tournaments, proposal

2026-12-25, answers read 2026-12-26 (**section 6 wins over sections 2 and 4**). **Status: nothing is built.** The user decides per event (take / change / drop) and answers the
questions in section 4 on a private page; the page is newer than this file where they differ.

## 1. The request (user, 2026-12-25)

- A further kind of career event beside the three eras and the clubs: "Reforged tournaments", 20 to 30, all unique, using
  what this version of the game can do.
- Visible from the start of the career, each limited by years, e.g. "1960+ 356 Cabrio Desert Challenge".
- Probably built before the co-op career (`COOP1-career-coop.md`).
- **Existing careers must not break.**

## 2. The 27 events

Kind: **a** = data only, the stock event record can hold it; **b** = a feature this version has (hours, rain, a day in N
minutes), not connected to the career yet; **c** = a new rule. Tracks by file name, `xN` laps, `r` reverse, hour of the
start. Minutes = driving time estimated from the default records (1/64 s). Win = all race and final prizes, set to the
stock income per minute of the same year.

| Year | Name | Cars | Races | Idea | Kind | Min | Fee | Win |
|---|---|---|---|---|---|---|---|---|
| 1950 | Class of '51 | 356 to 1955 | lemans (a day in 10 min) | one race, a day in 10 min; the 356 won its class at Le Mans in 1951 | b | 10 | 0 | 15000 |
| 1950 | First Light | 356 to 1955 | hometown x2 05:00, rockypas x1 06:30, park x2 08:00 | starts in the dark, each race 1.5 h later, the last one in the sun | b | 14 | 0 | 22000 |
| 1950 | No Mechanic | any 356 | farmland, foothills, canyon, forest, coastal | repair is closed until the event ends | c | 22 | 0 | 33000 |
| 1956 | Speedster Weekend | 356 Speedster, Convertible D | dolphin x2, coastal r, atlantic x1 | one model, the seaside tracks | a | 13 | 0 | 22000 |
| 1956 | Concours d'Elegance | any 356 A | foothills r, farmland r, castle | little for places, much for a race without damage | a | 14 | 0 | 24000 |
| 1960 | 356 Cabrio Desert Challenge | any open 356 | redrock x1, lostcany x1, redrock x1 r | the user's example: red rocks and canyons | a | 13 | 0 | 24000 |
| 1960 | Winter Cup | any 356 | country x1, snowy x2, summit x1 | three snow tracks, snowfall on Snowy Ridge | a | 15 | 0 | 29000 |
| 1965 | Monte Carlo Rally | 911 1965-1969 | alps, foothills r, coastal, monaco3 x2 | total time, the last stage on the night streets; the 911 won it in 1968 | a | 17 | 500 | 37000 |
| 1969 | Targa Tour | 911 Targa to 1973 | canyon, aquatica x1, farmland r | the game has no event for the Targa alone | a | 15 | 1000 | 41000 |
| 1970 | Middle Engine | 914, 550 A Spyder | hills x3, france x3, canyon r, uk x3 | tracks made of corners, power hardly helps | a | 22 | 3500 | 105000 |
| 1970 | Last One Out | 911, 914, 356 to 1973 | monaco1 x2, monaco2 x3, monaco3 x2, monaco4 x2, monaco5 x3 | five Monte Carlo circuits, the last of the standings drops out after each race | c | 18 | 3500 | 88000 |
| 1973 | RS and the Ring | Carrera RS 2.7 | nurburg x1 12:00, nurburg x1 20:30 | one lap by day, one into the night | b | 16 | 4500 | 75000 |
| 1975 | Rainmaker | 911 Turbo 3.0, 3.3 | autobahn, monaco4 x3, monaco1 x3 | rain | b | 14 | 10000 | 68000 |
| 1978 | Rush Hour | any to 1978 | autobahn, empire x2, industrial, germany x2 | 16 traffic cars | a | 20 | 10000 | 125000 |
| 1982 | Track Day | any 944 | gt1 x4, gt2 x4, gt3 x4 | the three raceways; no stock event uses a real circuit | a | 23 | 20000 | 205000 |
| 1988 | Road to Dakar | 959, 911 to 1988 | lostcany x1, redrock x1, canyon, lostcany x1 r, redrock x1 r | five stages, total time; the 959 won in 1986 | a | 18 | 20000 | 220000 |
| 1988 | Midnight Run | 911 Turbo, 944 Turbo S, 959 | empire x2 23:00, atlantic x1 00:30, aquatica x1 02:00 | night and police, caught = last place | c | 14 | 20000 | 170000 |
| 1989 | Carrera Cup | 911 Carrera 2 (964), no tuning | gt3 x4, gt1 x4 r, monaco1 x4 | eight identical cars | c | 21 | 25000 | 415000 |
| 1989 | Moby Dick | 935/78 | lemans (a day in 24 min) | Le Mans, a day in 24 min | b | 24 | 25000 | 480000 |
| 1993 | Flat Out | 964 Turbo, 928 GTS | autobahn r, lemans x1, atlantic x1 | the longest straights | a | 10 | 30000 | 245000 |
| 1993 | Night Shift | a police car, lent | germany x2 22:00, france x2 23:30, empire x2 01:00 | the player catches three racers | c | 13 | 30000 | 320000 |
| 1996 | Four Seasons | any 993 | park x3, dolphin x3, hometown x3, snowy x3 | park, sea, autumn town, snow | a | 22 | 35000 | 425000 |
| 1996 | 24 Hours of the Ring | 993, GT2 | nurburg (a day in 24 min) | Nurburgring, a day in 24 min, morning mist | b | 24 | 35000 | 455000 |
| 1999 | Sunset Boulevard | Boxster, open 911 | coastal, dolphin x2 19:30, aquatica x1 21:00, monaco5 x4 | the sun goes down in the course of the event | b | 16 | 45000 | 330000 |
| 2000 | Fifty Years | another car for each race | farmland 356, foothills 911 до 1973, forest 930 или 944, alps 964 или 993, autobahn 996 | five generations, needs a garage | c | 17 | 50000 | 425000 |
| 2000 | Race Cars Only | 935, GT1, GT2, GT3 Cup | gt2 x5, lemans x2, nurburg x1 | now only clubs admit them | a | 23 | 50000 | 560000 |
| 2000 | Round the World | any | germany x1, france x1, uk x1, hills x1, park x1, hometown x1, empire x1, redrock x1, dolphin x1, monaco1 x2 | ten short races, total time; ten is the limit of a record | a | 21 | 50000 | 520000 |

Together 94 races, about 469 minutes; the stock eras have 58 races, about 210 minutes.

With friends: Rush Hour loses its point (no traffic in co-op, the user's decision) and so does Midnight Run (3 racers + 5
police cars fill the 8 network slots, no opponents left). Night Shift and Carrera Cup suit friends best. Reforged events
make partners easier to find, since the era of the career no longer matters, only the year.

## 3. How existing careers stay intact (read in the decompile, not built)

- The save writes the year, the next race, the current event's index and the **whole event table with its size**
  (`00691E68`, size `00691E74`; save `00502AE0`, load `005029F0`). So new records must never reach the save file.
- Plan: append the Reforged records in a group of their own after the table is loaded; at save time write the stock 35 only
  (count swapped, current-event index made valid). The Reforged progress lives in a separate file beside the save, which
  the cloud copies along with the rest of the folder (`web/src/cloud/sync.ts`).
- Reforged events move neither the year nor the era. An older version and the PC game can still read the save.
- Lists per group are built in `00502BA0`, the row "event type" in `005053C0` / `00505010` / `00506AA0`.
- Check before a release: saves from the start, the middle and the end of a career, one Reforged event driven on each;
  in the stock file only money, car, market and track records may differ.

## 4. Open questions (recommendation first)

1. The year of an event: open once the career has reached it / by the car's year / no limit.
2. Old cars no longer sold: one fitting car always in the used market / sold new on order / by luck as today.
3. Money: as the events of the same year / half / double.
4. Repeats: yes, paid every time, as in the game / half from the second time / once.
5. Reward besides money: best place in the list + one prepared car per era / only the best place / a car for each event.
6. Opponents: an own cast per event out of the game's 35 drivers / the same seven.
7. Difficulty: as the events of that year / one step harder / the player chooses.
8. An era event left half done: untouched by Reforged / one unfinished event in all, as in the game.
9. Order: five pilot events solo (Desert Challenge, Class of '51, Concours, Monte Carlo Rally, Last One Out), then the
   rest, then co-op / all 27 at once / five and the co-op trial together.

## 5. To check in the game first

- The converted tracks have never been driven as a career race.
- Real driving times, old 356 cars most of all.
- Strength of the opponents per event, a few races each.
- Police together with seven opponents (single player; the network has 8 slots).

## 6. Decisions of the user, read from the page 2026-12-26

### 6.1 Rules

- **Opening year (new rule, for every event): the year in which the LATEST allowed car is on sale**, so that no opponent drives a
  car from the future. The career year only takes the steps 1950, 56, 60, 65, 69, 70, 73, 75, 78, 82, 88, 89, 93, 96, 97, 99,
  2000, so an event opens at the first step >= the latest first year of sale (`nfs5.car` +1F8, add-on cars by `pu_career.c`).
  Once open it stays open.
- Old cars: as now, by chance. Money: as the stock events of the same year. Repeats: yes, paid in full each time.
- Reward: only money and the best place in the list (no car). Opponents: an own cast per event. Difficulty: as that year.
- One unfinished event in all, as in the game: starting a Reforged event asks and clears the other one, and the reverse.
- Order: five pilots solo, then the rest, then co-op.
- **Tracks will be added later, and events with them, also in the middle of the list**: progress is stored by a permanent key
  of the event, never by its position; the list is sorted by a year/order field.

### 6.2 Events

Year = by the rule above. "Proposed" = my reading, not confirmed yet.

| Event | Answer | Year was -> is | What changes |
|---|---|---|---|
| Class of '51 | take | 1950 -> 1956, or 1950 with the 356 1100 only | proposed: 356 1100 only (ids 76, 77), costs the start cash |
| Winter Cup | take | 1960 -> 1965, or 1960 without the GS Carrera 2 | proposed: without it (id 119) |
| Targa Tour | take | 1969 -> 1973 | |
| Middle Engine | take | 1970 -> 1975 | the 914 1.8 is of 1974 |
| Track Day | take | 1982 -> 1993, or 1988 with the coupes only | proposed: coupes (138, 140, 141) |
| Moby Dick | take | 1989 | |
| 24 Hours of the Ring | take | 1996 -> 1997 | the 993 Carrera S is of 1997 |
| Race Cars Only, Round the World | take | 2000 | |
| No Mechanic | change | 1950 -> 1965 | user: another idea, one lap of the Nurburgring in any 356; needs a new name |
| Speedster Weekend | change | 1956 -> 1960, or 1956 with the Speedster only | user: 2 laps each, Redrock Ridge and Lost Canyons; proposed: Speedster only (104, 105) |
| Monte Carlo Rally | change | 1965 -> 1969 | user: without Pyrenees |
| Rainmaker | change | 1975 -> 1978 | user: snow instead of rain, Alps + the new tracks; same cars |
| Road to Dakar | change | 1988 | user: a 959 event, and a 928 event too (928 GTS: 1993), NFS3/NFS4 tracks |
| RS and the Ring | change, no comment | 1973 | **ask** |
| Carrera Cup | change, no comment | 1989 -> 1993 | the 964 Carrera 2 is of 1990; **ask** |
| Rush Hour, Flat Out, Four Seasons, Sunset Boulevard, Fifty Years | no answer | 1978, 1993, 1997, 2000 (1999 without the Boxster S), 2000 | **ask** |
| First Light, Concours d'Elegance, Desert Challenge, Last One Out, Midnight Run, Night Shift | drop | | |

17 events for sure (the Dakar one is two now), 22 with the five open ones. In the opening year each of them has a fitting car at
the new-car dealer; later, for most old cars, only the used market is left.

Three of the five pilots (Desert Challenge, Concours, Last One Out) were dropped; a new set of five is needed. Of the new rules only
"identical cars" (Carrera Cup) and "another car per race" (Fifty Years, open) remain.

## 7. Second round, 2026-12-26

The user confirmed section 6.2 as proposed ("all correct"): the car limits of the "Proposed" rows, the five pilots Class of '51,
Speedster Weekend, Winter Cup, Monte Carlo Rally, Carrera Cup; Flat Out, Four Seasons, Sunset Boulevard are in (Sunset without the
Boxster S, 1999), Rush Hour is out. 20 events decided.

New limits from the user:
- **No new mechanics except the 24 hours and night races. No hot pursuit in the career at all.** So Fifty Years (another car per race) is
  out, and Carrera Cup does not forbid tuning (all seven opponents drive a stock 964 Carrera 2; that is data).
- The user may add a track for a real event of Porsche's history.
- Perhaps three "High Stakes" events (Classic, Golden, Modern) for two, with an opponent car that adapts. My reading: a duel; the car comes
  from the "similar cars" pick of Quick Race (`runtime/ext/opp_similar.cpp`), out of cars sold by the career year. **To check: a career
  race with one opponent** (count at `+114`, always 7 in the stock data; standings, points and result pages have 8 rows).

**High Stakes, decided by the user 2026-12-26: a duel, best of three (no third race at 2:0), all races on ONE track, the loser gives his car
away and the winner gets it.** No fee. My rules around it, shown on the page as mine, not built:
- The opponent's car: another model of the same strength, tuning counted ("similar cars", `runtime/ext/opp_similar.cpp`), sold by the career
  year; picked once before race 1 and kept in the Reforged file. The player's car is fixed too: no change, no sale (offers `004F7DB0`).
- Cars change hands as they are, with parts and damage. The stock prize way (`004EDF00` -> `PrizeCars.Car` -> `00502270`) gives a plain new car
  of a type, so the parts must be added (`pu_demo.c` builds tuned cars).
- The only car cannot be staked (else no car and no money: the career is stuck; the stock game has no check for an empty garage at RACE).
- A race that is left, or a page that is closed, is a lost race, not a lost duel: write "race N started" before the race, count it on return.
  Giving the duel up, also by starting another event (one unfinished event in all), loses the car; the game warns before.
- 2:0 ends the event in our own record; the stock code ends one only when all races are done (`00503AD0`).
- With a friend the car really moves between two profiles: needs a confirmed result on both sides (server record). Open: `q-hswho`.
- Race 1 day, race 2 night, race 3 day.

**Day and night (user 2026-12-26: "almost all tracks have the choice now, except Zone Industrielle, update all proposals").** TOD1: only day and
night, no evening or morning; Monte Carlo is a night track with a day, Zone Industrielle is always night. So every race below has day or
night, no hours. TOD1 leaves the career on the track's own light, so a Reforged race must carry its own value (`pu_daytime_setup`).

The 20 decided events with day / night (keys; comments on the page: note ids `d-<key>`):

| Year | Key | Name | Cars | Races | Pilot |
|---|---|---|---|---|---|
| 1950 | `le51` | Class of ’51 | 356 1100 | lemans (a day in 10 min) | yes |
| 1956 | `speedster` | Speedster Weekend | 356 Speedster | redrock x2 day, lostcany x2 **night** | yes |
| 1960 | `winter` | Winter Cup | 356 без Carrera 2 | country x1 day, snowy x2 **night**, summit x1 day | yes |
| 1965 | `nomech` | Green Hell | Любая 356 | nurburg x1 day |  |
| 1969 | `monte` | Monte Carlo Rally | 911 1965–1969 годов | alps day, coastal day, monaco3 x2 **night** | yes |
| 1973 | `targa` | Targa Tour | 911 Targa до 1973 года | canyon day, aquatica x1 day, farmland r day |  |
| 1973 | `ring` | RS and the Ring | Carrera RS 2.7 | nurburg x1 day, nurburg x1 **night** |  |
| 1975 | `middle` | Middle Engine | 914 и 550 A Spyder | hills x3 day, france x3 **night**, canyon r day, uk x3 day |  |
| 1978 | `rain` | Turbo on Snow | 911 Turbo 3.0 и 3.3 | alps day, snowy x2 r **night**, summit x1 day |  |
| 1988 | `trackday` | Track Day | Купе 944 | gt1 x4 day, gt2 x4 day, gt3 x4 day |  |
| 1988 | `dakar` | Road to Dakar | 959 | rockypas x1 day, lostcany x1 r **night**, redrock x1 r day |  |
| 1989 | `moby` | Moby Dick | 935/78 | lemans (a day in 24 min) |  |
| 1993 | `cup` | Carrera Cup | 964 Carrera 2 | gt3 x4 day, gt1 x4 r day, monaco1 x4 day | yes |
| 1993 | `gt928` | Grand Tourer | 928 GTS | atlantic x1 day, dolphin x2 day, empire x2 **night** |  |
| 1993 | `flatout` | Flat Out | 964 Turbo и 928 GTS | autobahn r **night**, lemans x1 day, atlantic x1 day |  |
| 1997 | `seasons` | Four Seasons | Любая 993 | park x3 day, dolphin x3 day, hometown x3 day, snowy x3 **night** |  |
| 1997 | `ring24` | 24 Hours of the Ring | 993 и GT2 | nurburg (a day in 24 min) |  |
| 1999 | `sunset` | Sunset Boulevard | Boxster и открытые 911 | coastal day, dolphin x2 day, aquatica x1 **night**, monaco5 x4 **night** |  |
| 2000 | `racecars` | Race Cars Only | 935, GT1, GT2, GT3 Cup | gt2 x5 day, lemans x2 **night**, nurburg x1 day |  |
| 2000 | `world` | Round the World | Любая машина | germany x1 day, france x1 **night**, uk x1 day, hills x1 **night**, park x1 day, hometown x1 **night**, redrock x1 day, empire x1 **night**, dolphin x1 day, monaco1 x2 **night** |  |

44 new ideas on the same page (doc ids `t-<key>` below, questions `q-hswho`, `q-newtrack`, note `ideas2`; the first
round's documents stay untouched). `real` = history, on present tracks; `track` = history, needs a new track (`+name`); `idea` = no
history; `hs` = High Stakes. Opening years, prices and minutes are computed from `nfs5.car` and the record ladders of
`nfs5.trk`; minutes of events with a `+track` are a guess.

| Year | Key | Name | Kind | Cars | Races | Min |
|---|---|---|---|---|---|---|
| 1950 | `gmund` | Gmünd to Stuttgart | real | 356 1100 | alps day, forest **night**, germany x1 day | 14 |
| 1950 | `glockner` | Ferry’s Road | track | 356 1100 | +glockner day, +glockner r **night** | 16 |
| 1950 | `hsclassic` | Classic High Stakes | hs | Любая машина Classic | forest day, forest **night**, forest day | 15 |
| 1956 | `liege` | Liège–Rome–Liège | real | 356 до 1955 года | farmland day, forest **night**, alps **night**, coastal day, farmland r day | 27 |
| 1956 | `ice` | Ice Race | track | 356 и 356 A | +ice x4 day, +ice x4 r day, +ice x6 **night** | 12 |
| 1956 | `mille` | Mille Miglia | track | 356 A, купе, кабриолет и Speedster | +assisi x2 day, +capri x2 day, +assisi x2 r **night**, +capri x2 r **night** | 16 |
| 1960 | `california` | California Speedsters | track | 356 Speedster и Roadster | +laguna x4 day, +laguna x4 r day, dolphin x2 day | 21 |
| 1960 | `super90` | Super 90 | idea | 356 B Super 90 | uk x3 day, hills x2 **night**, canyon r day | 19 |
| 1960 | `roadnights` | Roadster Nights | idea | 356 B Roadster | hometown x2 **night**, dolphin x2 **night**, park x2 **night** | 17 |
| 1965 | `solitude` | Last Solitude | track | Любая 356 | +solitude x2 day | 15 |
| 1965 | `carrera2` | Four Cams | idea | 356 Carrera 2 | autobahn **night**, france x3 day, gt1 x3 day | 22 |
| 1969 | `transam` | Under Two Litres | real | 911 1965–1969 годов | hometown x2 day, gt1 x3 day, empire x1 **night** | 21 |
| 1969 | `swedish` | Swedish Rally | real | 911 1965–1969 годов | country x1 **night**, summit x1 r **night**, snowy x2 **night** | 15 |
| 1969 | `corse` | Tour de Corse | real | 911 1965–1969 годов | canyon day, canyon r day, canyon **night** | 11 |
| 1970 | `panam` | Carrera Panamericana | real | 550 A Spyder | lostcany x1 day, rockypas x1 day, redrock x1 r **night**, lostcany x1 r day, atlantic x1 day | 20 |
| 1970 | `targa56` | Targa Florio ’56 | track | 550 A Spyder | +madonie x1 day, +madonie x1 r day | 16 |
| 1970 | `hsgolden` | Golden High Stakes | hs | Любая машина Golden | redrock x1 day, redrock x1 **night**, redrock x1 day | 10 |
| 1973 | `tourauto` | Tour de France Auto | real | 911 и 914 до 1973 года | farmland day, lemans x1 **night**, castle day, france x2 **night**, alps r day, coastal day | 27 |
| 1973 | `iroc` | Race of Champions | real | Carrera RS 2.7 | gt1 x3 day, gt2 x4 day, gt3 x3 day, gt1 x3 r day | 24 |
| 1973 | `daytona` | Daytona ’73 | real | Carrera RS 2.7 | gt3 (a day in 10 min) | 10 |
| 1973 | `turini` | Night of the Turini | real | 911 S 2.4 и Carrera RS 2.7 | alps **night**, castle **night**, alps r **night** | 14 |
| 1973 | `safari` | Safari | real | 911 S 2.4 и Carrera RS 2.7 | redrock x1 day, rockypas x1 r **night**, lostcany x1 day, redrock x1 r day | 15 |
| 1973 | `targa73` | The Last Targa | track | Carrera RS 2.7 | +madonie x2 day, canyon day | 18 |
| 1975 | `marathon` | Eighty-Six Hours | real | Любая 914 | nurburg (a day in 24 min) | 24 |
| 1975 | `widow` | Widowmaker | idea | 911 Turbo 3.0 | castle day, castle **night**, autobahn day, autobahn **night** | 17 |
| 1978 | `weissach` | Weissach Test Day | track | 911 Turbo 3.0 и 3.3 | +weissach x5 day, +weissach x5 r day, +weissach x6 **night** | 19 |
| 1978 | `nightbahn` | Midnight Autobahn | idea | 911 Turbo 3.0 и 3.3 | autobahn **night**, germany x2 **night**, industrial **night** | 14 |
| 1982 | `lm944` | Seventh at Le Mans | real | 944 1982 года | lemans (a day in 10 min) | 10 |
| 1988 | `turbocup` | Turbo Cup | real | 944 Turbo S | nurburg x1 day, germany x3 day, gt2 x5 day | 24 |
| 1988 | `f961` | The Other 959 | real | 959 | lemans (a day in 10 min) | 10 |
| 1988 | `fourcyl` | Four Cylinders | idea | 356, 914 и купе 944 | hills x3 day, dolphin x2 day, uk x3 day, park x2 **night** | 21 |
| 1989 | `norisring` | Norisring | track | 935/78 | +norisring x8 day, monaco5 x5 day, +norisring x8 **night** | 18 |
| 1989 | `hsmodern` | Modern High Stakes | hs | Любая машина Modern | nurburg x1 day, nurburg x1 **night**, nurburg x1 day | 23 |
| 1993 | `nardo` | Nardò | track | 928 GTS | +oval (a day in 10 min) | 10 |
| 1993 | `frontmotor` | Front Engine | idea | Любая 944 и 928 GTS | atlantic x1 day, farmland day, aquatica x1 **night**, autobahn r day | 15 |
| 1996 | `globalgt` | Global GT | real | 911 GT2 и 993 Turbo | gt3 x4 day, nurburg x1 **night**, gt1 x4 r day, lemans x1 day | 26 |
| 1996 | `empirenight` | Empire Nights | idea | 993 Turbo | empire x3 **night**, monaco4 x4 **night**, empire x3 r **night** | 22 |
| 1997 | `mcday` | Monte Carlo by Day | idea | Boxster 1997 года | monaco3 x3 day, monaco2 x4 day, monaco1 x3 day, monaco4 x3 day, monaco5 x4 day | 23 |
| 1999 | `supercup` | Supercup | real | 911 GT3 Cup | monaco1 x4 day, gt1 x5 day, gt2 x5 r day, monaco2 x5 day | 26 |
| 1999 | `airwater` | Air and Water | idea | 911 Carrera 993 и 996 | castle day, gt3 x4 **night**, alps day, nurburg x1 day | 23 |
| 1999 | `coast` | Coast to Coast | idea | 911 Carrera 996 | atlantic x1 day, hometown x1 day, country x1 day, summit x1 day, rockypas x1 day, redrock x1 day, lostcany x1 day, empire x1 **night**, aquatica x1 **night** | 30 |
| 1999 | `triple` | Three Days | idea | GT2 и GT3 Cup | gt3 (a day in 10 min), nurburg (a day in 10 min), lemans (a day in 10 min) | 30 |
| 2000 | `lm98` | Le Mans ’98 | real | 911 GT1 | lemans (a day in 24 min) | 24 |
| 2000 | `turbos` | Twenty-Five Years of Turbo | idea | Любой 911 Turbo | autobahn **night**, alps r day, lemans x1 day, farmland day | 16 |

Sources of new tracks: Gran Turismo 4 courses already unpacked in `M:/Games/gt4_src/vol/extracted/crs`, same way as Le Mans and the
Nurburgring: `sarthe_old` (Le Mans without the chicanes, right for every Le Mans event before 1990), `icerace`, `laguna`, `assisi`,
`capri`, `testcourse`/`oval`; none of them converted or looked at yet. By OpenStreetMap centre line (`build_frd.py`), scenery by hand:
Solitude, a part of the Targa Florio, Weissach, Norisring, Grossglockner. Same licence question as for the two GT4 tracks.
