# LM1: Le Mans endurance (24 hours in 10 minutes)

User request (2026-12-14): a new web mode, the "24 Hours of Le Mans" cut to 10 minutes, with day and night, on the Circuit de la
Sarthe; whoever leads when the time runs out wins. Online from the start.

## LM2: the "24 hours" mode (user 2026-12-15)

The user: a mode "24 hours (10 minutes)" next to Hot Pursuit with every converted NFS4 track + Le Mans + Nurburgring and
the day/night cycle; Quick Race on Le Mans / Nurburgring is a normal lap race by day; online the same mode, NFS4 + GT4
tracks only; Landstrasse back to a day track.

- **Single Player:** "24 hours..." (strings 30104/30105, command `SETTYPEENDURANCE`, screen `endurance`) in
  `runtime/ext/pur_hot_pursuit_menu.cpp` (the Hot Pursuit menu module): the stock Quick Race setup as the player left it,
  the track lists (004FBC10) keep the records whose name id (+4) is >= 0x2000 = the converted and GT4 tracks
  (`nfs5ext.names`), the frontend returns to `endurance` after a race (006E2F00). Any other `SETTYPE*` clears it.
  `pur_menu_endurance()` is what `pu_lemans.c` asks at the race start.
- **Layouts:** `tools/endurance_layouts.py` (run by `make_mod_layer.py`) writes the layer's `singleplayer.lay` from the
  install's (the PUR-W one): Quick Race, Quick Knockout, Knockout, Hot Pursuit one row up (230..302), "24 hours..." at
  326, Back unchanged; `Endurance.lay` = `QuickRace.lay` with the header 30106 "24 hours". Never written through the
  install's hard links.
- **Online:** MODE row 4 "24 hours" (`pu_ext.c` RACE_MODES 5, the table at 006C1F40 ends at +20; `netgather.mjs`
  RACE_MODE_24H, bots fill the free slots as in PvE). A race is endurance when COMM_MODE 00657404 != 0, 006573E8 = 3 and
  00657408 = 4, the same on every client. `nettest.c endurance_tick` (every FE frame, real users): on the creator's create
  screen with MODE 4 the track lists are the converted + GT4 ones (first row selected), whole again elsewhere.
- **Laps:** an endurance race has 99 laps (it never ends by laps; short NFS4 tracks make 10+ laps in 10 minutes). The lap
  update stores the lap time at car +B28 + 4 x lap unchecked (8 slots, then +B48 = the race position): past lap 8 the
  dword is kept (`lm_lap_slot`, restored in `pu_pur.c sub_00416310`; until 2026-12-15 only on the stock way, but every
  race goes through `pur_fx_lap` since the pursuit module is in, so the guard never ran). The lap panel (00432B60) leaves out the total
  (its text from 00432F7E, an `_itoa` of 006573F0): "lap 3", not "3/99". The tray's label is "CLOCK" ("24 HOURS" until 2026-12-28).
- **GT4 tracks' physics** (sand, the AI's straights in `hs_ai.cpp`) follow the track in every race: `LM_GT4_TRACKS`,
  default `lemans,nurburg`. `LM_TRACKS` (pu_lemans.c) is now a test aid only: races on those tracks are endurance races.
- Fixed on the way: the time-up's "network race?" read 00657408 (ON1 made it the race mode) instead of COMM_MODE 00657404;
  the tray's "is a stock panel shown" test (+8 bit 1 of the HUD objects) is never set in some HUD layouts (no tray since
  2026-12-14 evening): the tray now hides only in the replay (005E99F4 = 2).
- **Morning mist** (user 2026-12-15: "a little morning fog at dawn, on the GT4 tracks only"): `pu_lemans.c mist_at` thickens
  it from 04:30 to 05:45, holds it to 06:45, gone by 09:00 (race clock ~7:32 .. 8:59 of 10 min), on `LM_GT4_TRACKS` only.
  `r_web.c r_mist`: world draws get fog density game + `LM_MIST` (0.002 /m at the thickest: 26 % at 150 m, 55 % at 400 m) in
  a pale blue-grey (0.80, 0.83, 0.87) mixed into the game's fog colour by the densities' shares, the light of the hour tints
  it (renderer `fog()` x `dayl()`); the sky and its backdrop ring a constant 30 % of it at the thickest; additive draws and
  the sun none.
- **The sun's course** (user 2026-12-15: "the sun should go down for the night"): the game places the sun once at the
  track's load (00460780: the sky .bin's sun_x/sun_y on the dome into the sun object +0x11C) and its draw 00460290 projects
  +0x11C every frame. `pu_lemans.c lm_sun` (pu_hooks.c 45D6F6 / 45D25C, ecx = the sun object 00627E5C) rewrites it in an
  endurance race: at the start hour where the track has it, on an arc that sets at 21:36 and rises at 05:36, 15 degrees of
  azimuth an hour, straight down (out of view) under the horizon. The renderer still fades the sun with the light (r_web.c
  g_dl_sun). Other races keep the loaded position (written back if an endurance race touched the object).
- **The loading screen after a night race was dim** (user 2026-12-15): the light of the hour is set by the race HUD and was
  never cleared when the race was left, and the next race's loading screen is already in race video mode. `r_setvideomode`
  now drops the light and the mist at every mode switch; the HUD sets them again in the race.
- **"24 hours..." was drawn half lit** (user 2026-12-15, as Hot Pursuit on 2026-12-02): the menu opens on the file's last
  button; `endurance_layouts.py` puts the new button right after Hot Pursuit so Quick Race stays last.
- **The beams came on in a step at dusk** (user 2026-12-15): renderer.ts `headAt` switched them between the day share
  (`tn.h2.w`) and full on `night > 0`; now `mix(day share, 1, night)`, so with LM1's `g_dark` (0 at light 0.65 .. 1 at
  0.2) they grow over ~21:15 .. 22:20 (shots: nothing at 21:05, faint 21:32, more 21:55, full 22:18). Stock night tracks
  (the game's flag = 1) are unchanged.
- **Lamp posts glow 24 hours** (user 2026-12-15): the converter takes the HS tracks' glow table from `trn.ini` (NFS4's
  night lights all of them; the day `tr.ini` has many at size 0), `_mod/tools/track/nfs4_glows.py glow_ini()`; the night
  FRDs bring no other light positions. 18 crps + flare.dat (65 records) rebuilt; make_mod_layer.py now carries flare.dat
  (the local layer had none since 2026-12-06).
- **Le Mans shoulders slowed the cars** (user 2026-12-15: "asphalt in GT4, grass in NFS5"): GT4 runway attribute 12 (the
  3 m verge outside the edge line on every straight, texture 01_01_3 = asphalt) was mapped to grass (3);
  `gt4_crp.py RUNWAY_SURFACE[12] = S_ASPHALT`. Only 3333 triangles' surface changed (CRP structural diff). A/B on a test
  line along the Mulsanne verge: before 200 -> 115 km/h, after the cars keep accelerating; the gravel at Dunlop still
  slows (200 -> 50).
- **Nürburgring "many broken trees"** (user 2026-12-15): a Nordschleife tree is 3 crossed cards around a shared centre
  vertex, each in 2 folded halves, plus a trunk prism; grouping by part centres within 0.3 m made 64k "trees" of halves and
  lone trunks that the thinning cut apart. The nurburgring profile groups parts that share a vertex (`tree_touch_merge`,
  11,053 trees), LOD0 budget 225k (2,790 whole trees), far LODs only the front rows (18 m). nurburg.crp 27.7 -> 34.2 MB,
  frame rate unchanged (77 fps median over a lap). A full AI lap (4 cars, 20.8 km, past slice 4096): no stalls or traps.
- **NFS4's own night light**: docs/tasks/NIGHT1-nfs4-night-light.md (the 10 tracks with a night FRD blend their vertex
  colours to it by the dark; `.ncl` sidecars laid in by make_mod_layer.py).
- **Far "splinters"**: docs/tasks/FAR1-far-splinters.md (hard cutouts take alpha-to-coverage under MSAA).
- **The snowflakes glowed at night** (SNOW1, user 2026-12-15): the precipitation (ATM1 "Осадки"; the object 00627E08, its
  snow +4 / rain +8 / spray +0xC emitters) is drawn at once from the frame's 00459020 (0x468B94): two 004564E0 calls (rain
  then snow, 0x4591B0 / 0x4591B8, each 00468410 runs the emitter's vertex list through the renderer object) with depth
  write off, additive (blend 1, depth test 3, texture `sno0..3` / `ran0..3`); the wheels' spray from 00459200 (0x43A545)
  -> 00457E60 (0x45923C). The night left additive draws undimmed (they are lamps and glows). New hooks (gen.sh HOOKS)
  0x4591B0 / 0x4591BD and 0x45923C / 0x459241 bracket them (pu_hooks.c -> r_web.c `r_precip`): those draws take the
  world's light of the hour whatever their blend (not NIGHT1's track light). `SNOW1=0` = the old look, `PRECIPLOG=1` logs
  the draws' state. Snowy Ridge (`snowy`, snow 0 -> 1.0 at slice 471 -> 0 at 781): the flakes are faint blue specks at
  night, white by day as before (light 1.0). Rain: only the stock Landstrasse/Autobahn sky has rain (`autobahn.bin`),
  not in the mode; the same hook covers it (not shot-tested).
- **Fireworks over Route Adonf** (FW1, user 2026-12-15): NFS4's night France (`trn.ini [special] fireworks=2,
  fireworksAngle=0.35`) bursts shells at one place beside the track; `runtime/pu_fireworks.c` (its header: NFS4's
  004CD930 update / 004CBCF0 draw, the numbers) runs the same 3 shells on the race tick and draws them from the sky pass
  (pu_hooks.c 45D6FB, after the sun; r_web.c `r_fx_streaks`), every colour x `lm_night()`. The converted france keeps
  NFS4's coordinates (the eye at the start: 151, 15, -884; NFS4 vroad 0: 141, 14, -887), so the bursts stand where NFS4 has
  them: 0.6..1.8 km off the start end (+x, -z), 670..720 m up. Near the start they stand 30..45 degrees up, above the
  view; they are seen ahead on the lap's return leg (shot 2026-12-15: white, yellow and red bursts over the trees at 02:10).
  `FW=0` off, `FW_TEST=1` by day too, `FW_WIDTH`, `FWLOG=1`. No data file: the one track's four ini numbers are in the
  table at the top. Not ported: NFS4's boom sample near a burst, its holiday rule (period 15 on every night track on
  Dec 31, Jul 4 ...), the meteors of the same functions (`meteor=` in the night inis: France 1, Coastal 3, Gt1 12 ...).
  Not in the reflection cube; online each screen bursts its own shells.
- **Best laps 00:00.01 and a record of 00:00.01** (user 2026-12-15, a 24-hours race finished 9th with no lap done):
  the race end (00416AC0) copies the lap times of 006573F0 laps from +B28 to +CDC and takes the smallest that is not 0
  as the best lap +CFC (the summary's BEST LAP; the results' lap records 00433A20 insert it). With 99 laps it read 91
  dwords past the 8 slots (the position, the state...) and wrote them over +CFC..+E68: every best lap became 00:00.01
  and the player's went into the lap records. Now: `lm_lap_done` (after either lap update body) keeps each racer's best
  lap of all its laps (`g_best`, by its id +520); at the time up (`freeze`) each car's 8 slots get that best alone
  (`best_into_slots`: a car with no lap finished keeps 0, its first slot could hold a stale 28:02.48) and the race gets
  8 laps again (every car has finished, so the lap update leaves them alone). Shot 2026-12-15: Raceway 3 minutes, best
  laps 2:32.31 ... (= the tracked laps), the cars with no lap 00:00.00, the player's 2:55.50 a real 3rd lap record.
  Saves that got the 00:00.01 record: `pu_ext.c sub_004fae20` (the track table merge) puts the data file's place back
  for any place under 1500 (23 s; the table is in 1/64 s, the shortest stock place is monaco5's 1:02.48); the game writes
  the table back with the next record.
- **"You need a higher place to continue" after a 9th+ finish** (user 2026-12-15): not reproduced. The only such text
  in the game is hud.loc 0x46F0 "You must place in the top 3 of a tournament to advance in Evolution Mode", shown by
  00426C90 for race mode 4 (006573E8, Evolution tournaments) with 006577D8 set; a 24-hours race is mode 0 (the Quick
  Race setup) and shows Race Summary then Lap Records (texts logged with `LM_TEXTLOG=1`, `pu_pur.c sub_004312b0`). The
  summary has 8 rows (hud.loc ordinals 1st..8th, 0x46C4..0x46CB): a player 9th or lower is not listed.
- **The summary for a 9th+ player and laps not done** (user 2026-12-15): `pu_ext.c sub_0042c110` (OVERRIDE; the Race
  Summary refresh, vtable 005B2E60) fills row 8 again with the player (0042C210 with row 7), writes the player's own
  place ("10th") in its first cell (table +120h: cell = table + 4 + (row * 6 + col) * 32) and highlights it (table
  vtable +8, 1-based row); cells holding the stock "no lap" values (26:02.48 bot, 00:00.00 player) show --:--.--.
  Network races (mode 3) untouched. Shot 2026-12-15: Raceway 2 minutes, the idle player 10th in row 8.
- **The online 24 hours list was never filtered** (user 2026-12-15: point to point tracks offered): `endurance_tick`
  asked COMM_MODE != 0, but the web's online game sits on the create screen with COMM_MODE 0 (NET); now the create
  screen itself counts. online_test --mode 4: "online 24 hours track lists: 21 / 21", the race on Celtic Ruins.
- **The announcer:** the speech archive (GameData/Speech/zzzxeng.viv, index oneshots.txt) has `Tocont-needNth[place]`
  (Phrase_kTourToContinue) and `PG-youlostrace` (Phrase_kLostRace). Not traced: in the test profile the announcer
  says nothing at the finish (`LM_SPEECHLOG=1` logs the picks of 004A8E60 and every play of 004A9C10, both OVERRIDEs).
- **TRK6: all converted tracks' records in 1/64 s:** `_mod/tools/track/records_64.py` (PC FEData/Data/nfs5ext.trk x
  64/100, backups `_mod/backups/TRK6-records-64-20261215`; the PC saves still hold the pre-TRK2 Monaco ladder, nothing
  to convert there), `nfs5_frontend.py set_records` x 64; the web merge (`sub_004fae20`) replaces a save place equal
  to a data place but for its time = that time x 100/64. Raceway place 1 now 1:36.96 (shot).
- **Lap records of Le Mans and the Nürburgring:** the public converter gives an extra track monaco1's ladder (1:25.00);
  `make_mod_layer.py extra_records` sets it as TRK2-5 meant to for the NFS4 tracks: place 1 = 0.92 x an AI 911 GT1 lap,
  names, cars and gaps from a stock ladder (Le Mans: castle's, the Nürburgring: alps'). The AI GT1 laps (2026-12-15,
  a fresh test profile has no GT1, so a 911 Turbo 3.6 with "similar cars"): Le Mans an AI 911 GT1 4:21.65 (the Turbo
  4:59.03); the Nürburgring the AI Turbo 3.6 ~8:19.5 x 0.89 (the GT1 / Turbo 3.6 ratio of Raceway 0.90 and Le Mans 0.875)
  = 7:25. Place 1: Le Mans 4:00.72, the Nürburgring 6:49.40. The record times are in 1/64 s (the game's ticks: the
  Lap Records panel shows monaco1's place 1 5440 as 1:25.00 and Raceway's 10816 as 2:49.00). TRK2-5 wrote its NFS4
  ladders in 1/100 s, so they show 1.5625 x slower than meant (Raceway place 1 2:31.52 against an AI GT1 lap of 1:45.4);
  not changed here.
- Track lengths (road edges): Raceway (gt1) ~3.9 km is the shortest converted track, the AI laps it in ~2.8 min, so 8 laps
  in 10 minutes take a very fast human. The lap slots past 8: tested with `LM_LAPSKIP=7` (every car starts on lap 7) on
  Monte Carlo 3, 5.5 minutes: laps 8 -> 9 -> 10 counted, best laps tracked (85.34 ... 125.12 s), the results shown, no
  crash.
- **Always 10 minutes, a new name (user 2026-12-28):** few people played it online (22 of 351 races in a week; alone nobody
  stayed 10 minutes) and "24 hours" sounded like a day. Players read "10 min race (day-night cycle)" (button "10 min race...",
  online MODE "10 min day-night race" and in the games list "10 min day-night", both are
  narrow; the time of day row "day-night"; the tray "CLOCK"); code, logs and `/status` keep "24 hours" / `24h`. The race time
  row shows "10 minutes" alone and stays row 1 (laps 2), so pages from before race the same 10 minutes in a new room; a room of
  an old page with another time still works. Below: how it was until then (`LM_DURROW` is gone).
  Released 2026-12-28 15:53 UTC (wasm d6d1db53490c, page 202612281533); the online server was not touched.
- **Race time (user 2026-12-18):** 3, 10, 24 or 60 minutes, 10 by default, in place of the laps row of the track screen
  (single player location.lay, online locationMP.lay), in the "24 hours" mode only. `Track1.Laps` is a list accessor of
  string ids (vt 005B518C: +14 rows, +18 the row, +24/+28 the rows' string ids, the text through 004E06D0; built by
  004F9790 with 004BB680 from the table 005B9650, ids 420..427 = 1..8 laps); `runtime/nettest.c` duration_tick (every
  menu frame) gives it the table 30107..30110 ("3 minutes" .. "1 hour") and 4 rows while the mode is on, and the label
  13508 / 22804 reads 30111 "race time" (`pu_pur.c` pur_string). The row picked is the race's laps as for any laps row
  (004FC0B0: row + 1), so online it reaches the joiners as the laps do; `lm_race_on` turns laps 1..4 into the minutes
  before it sets 99 (`LM_MINUTES` still overrides). The player's own laps row comes back when the mode ends; the race
  time picked stays for the session. Online the creator's MODE "24 hours" now stays on through the create screen's own
  screens (its track screen, vt 005B9684, had the lists whole again: a point to point track could be picked there) until
  the create screen says otherwise or the player leaves (main menu, lobby, servers, a joiner's screen). Tests: single
  player row 0 picked -> "endurance 3.00 min (24 hours, laps 1 -> 99)"; online `LM_DURROW=0` -> host and joiner both
  "3.00 min (online 24 hours, laps 1 -> 99)", default 10.00 min laps 2; shots of both track screens: "race time
  10 minutes", the online one with Le Mans and the list still filtered.
- Tests: `NETTEST=quickrace,NETTEST_24H=1,NETTEST_PICK=Track1.Track%3Draceway` (pick values lower case);
  online `online_test.mjs --mode 4 ... --env "NETTEST_UI=1,...,NETTEST_TRACK=Le Mans,LM_MINUTES=0.5"`. Shots of the
  track screens: `NETTEST=quickrace,NETTEST_SHOWSP=3` (the "24 hours" setup, then its track screen) and online
  `NETTEST_LOCMP=1` (the creator opens locationMP and stays; `--shot "\[H\].*server: humans 2"`).

## How it works

- **The mode decides** (LM2, above); a race of it has no lap target. Knockout races stay normal.
- **The clock** is the simulation tick (64 per second, stops in the pause), from the green light (tick 0x1C0).
- **Time up:** every racer still running finishes on the same tick, as the stock finish (00416310) leaves a car: +B50 = 2, +B14 = the
  tick, +B24 = tick - 0x1C0 (the race time the board and the results show). The finish table (00608B38, sorted by the progress +AF8,
  then +B14) gives the order; the player's +00606850 = 0x14 (10 in a network race) ends the race.
- **HUD:** a tray like the game's panels at the bottom centre: `TIME LEFT m:ss` (blinks in the last minute, `TIME UP` after) and the
  hour of the day. Queued through the HUD text flush (0041A330 from 00425B1A), hidden in the replay (005E99F4 = 2).
- **Day and night:** 24 hours over the race from 16:00 (the real start) back to 16:00. Keys of the light of the hour (world and sky
  rgb) in `runtime/pu_lemans.c` (June: sunset ~22:00, sunrise ~6:00).
  - The clock runs unevenly (user 2026-12-15: it was light again at 6 of 10 minutes; the race should end a little after dawn):
    `hours_since_start` maps the race share through keys 16:00 at 0 %, sunset 21:30 at 30 % (3:00), dawn 05:30 at
    `LM_DAWN_AT` (82 %, 8:12), full day 09:00 8 % later (9:00), 16:00 at 100 %. Dusk lamps ~3:13, the night ~23:00-04:30 is
    3:58 to 7:32 (3.6 min, was 2.3), day (07:30) from 8:39, so about 1:20 of morning before the flag. Evenly before
    (`LM_DAWN_AT=0`): sunset 2:17, dawn 5:37, day from 6:27.
  - `runtime/web/r_web.c r_daylight`: per draw, uniform 44..47 (`renderer.ts dayl()`): the HUD's passes nothing, the sun and its
    flares (pu_hooks.c 45D6F6/45D25C) the sky's colour fading below light 0.3, the sky (depth test always: the sky pass 0045D4F0
    sets 00537830(7)) the sky's light, additive draws (lamps, glows) nothing, everything else the world's light. The fog colour
    takes the light too. The headlight beams (HEAD1/HEAD2) add after it.
  - The beams' night strength: `pu_paint.c` takes max(the game's night flag 00628A28, `lm_night()`).
  - The lamps: on for every racer from the start (user 2026-12-14: lights on by default on this track; forced through
    the countdown and the first second), again at dusk for a racer who switched them off, never off at dawn.
    The bits ride the online car state (LAMP-NET), so remote players see them.
  - Not the game's night flag: it also picks the night gauge textures (0042E710 / 0042F3A0) and loads night.psh at the race setup
    (00452590), so switching it mid-race would draw unloaded textures.
- **Replay:** the replay re-runs the race from tick 0, so the clock, the night and the time-up run again (same order).
- **Online:** every client runs the same clock from its own tick (the race starts together) and finishes all cars locally.
  Verified with two browsers: time up at 30.0 s on both, same leader. Known limit: remote cars are seen ~1 frame of network late,
  so two cars within a few metres at the end can rank differently on the two sides (no host-authoritative order yet).

## Environment

| Key | Default | Meaning |
|---|---|---|
| `LM_ENDURANCE` | on | `0` = off |
| `LM_TRACKS` | none | tests: every race on these tracks (directory names, comma list) is an endurance race |
| `LM_GT4_TRACKS` | `lemans,nurburg` | the GT4 tracks: sand and the AI's straights (`hs_ai.cpp`), in every race on them |
| `LM_MINUTES` | menu | race length for every endurance race, over the race time picked (fractions for tests) |
| `LM_START_HOUR` | 16 | the hour at the green light |
| `LM_MIST` | 0.002 | the morning mist's extra fog density at its thickest (1/m), GT4 tracks; `0` = off |
| `LM_DAWN_AT` | 0.82 | the dawn's share of the race; `0` = the clock runs evenly |
| `LM_NIGHT` | 1 | night light x k (tests) |
| `LM_LAPLOG` | off | `1` = log every lap line crossing of an endurance race (lap, slots, tick) |
| `LM_LAPSKIP` | 0 | tests: every car starts this many laps on, to reach the laps past 8 in a short race |
| `LM_SPEECHLOG` | off | `1` = log the announcer's phrase picks (004A8E60) and plays (004A9C10) |
| `LM_NETLOG` | off | `1` = log the online create screen's state (network, screen, slot, MODE) on change, and the track list's accessor and rows when the list changes |
| `LM_TEXTLOG` | off | `1` = log each new HUD/menu text once with its caller (finding which screen says what) |

## Track

- Placeholder: generated from OpenStreetMap (relation 2126739, ODbL) by `nfs5-track-tools/tools/track/build_frd.py` (D2.0:
  centreline -> NFS4 folder with flat road, kerbs, grass, barriers) -> `convert_track.py`. 2960 slices load and race in the web.
- The data layer: `tools/make_mod_layer.py --extra <converter out> --extra-name "Le Mans"` (track id 42, name id 8211).
- The real course: Gran Turismo 4 (NTSC-U, the user's disc), `crs/sarthe24` (= `sarthe`: the 2005 layout with the chicanes;
  sarthe24 adds a time-of-day sky). Never commit any of it, nor anything made from it. Own decoders (no third-party GT tool code;
  Nenkai's PDTools/GTPS2ModelTool forbid AI use and were not used) in `M:/Games/gt4_tools/gt4course`, outputs in
  `M:/Games/gt4_src/out/<course>/`:
  - `crs_container.py` (64 section offsets), `tex1.py` / `course_tex.py` (Tex1: GS PSMT4/PSMT8, CSM1 palettes, colours 0..127 =
    x2), `mdls.py` (models: byte code + VIF strips; 291k triangles, 0.002 m deltas, UV int16/4096, colour 0x80 = 1.0; op 2b n =
    texture set), `runway.py` / `adfile.py` / `drive_export.py` (RNW4 collision mesh with surfaces 0 asphalt, 1 kerb, 2 grass,
    3 gravel, 12 verge, +0x100 pit lane; wall polylines; grid; pit; the .ad AI lines, no speeds stored).
  - GT4 is x east, y up, z south (metres); the NFS4/PU world takes (x, y, -z); the z flip alone gives PU's winding (stock road
    triangles have cross(v1-v0, v2-v0).y < 0), no extra reversal.
  - `gt4_slices.py` -> `build/slices.json` (2968 slices of 4.595 m, widths from the runway) -> `nfs5-track-tools build_frd.py`
    (slices mode: the measured cross-sections) -> `convert_track.py` (AI, keys, sound, sky, map); `gt4_hsw.py` writes the walls
    (4060 edges: both lap boundaries, the pit wall island, the blocks across the old Mulsanne straight) over the converter's.
  - The visible + collision geometry (`lemans.crp`, `lemans.fsh`) straight from the GT4 mesh with its UVs (`gt4_crp.py`, ~20 s), since
    NFS4 FRD polygons carry no UVs; copied over the converter's output, then the data layer.
    - Collision = GT4's runway (the visual road is exactly it): asphalt 1, kerb 2, grass and verge 3, gravel 5 (the sand traps), steep scenery near the
      track 0xC000, trees/crowd/cards/decals none. Trees thinned to ~2000 whole trees (nearest rows kept), crowd 1/3.
    - Budget (first build drew ~10.8k draws a frame, 11-15 fps): articles per 4 blocks (terrain per 8), textured LOD0 to 350 m,
      a baked-colour LOD1 (one white material, texture colour in the vertex colours) to 1200 m and a coarse LOD2; props, crowd,
      flags to 150 m; small both-clamped textures in 4 atlases. Now ~1000 draws, 137 fps / 6.6-7.3 ms (1280x960, 6 cars).
    - GT4's dark road decals (texture set 16: the grandstands' shadows) blend on the PS2 so they only darken part way; as plain
      alpha at full strength they made the pit straight black. `--shadow-alpha` (0.45) scales their alpha.
    - Keyed cutouts that tile (GT4's forest walls `01_06_6`, fences): the web renderer's hard path clamps a cutout whose
      UVs stay in 0..1 and keeps the game's sampler for one that tiles, which smeared the edge texel along the walls
      (striped dark slopes beside the Mulsanne straight, user 2026-12-14). `split_uv_periods` cuts them at every whole
      period (7468 triangles) and moves each piece into 0..1. The triangles that already sat inside one period but not the
      first (u -2.55..-2.01) are moved into 0..1 too (1261): left alone, the writer shifted their whole primitive by whole
      periods (no negative UVs) and the cut pieces with it (u 1.15..4.0 in lemans.crp), and the walls streaked again
      (user 2026-12-15, the first chicane).
    - Alpha-blended cards that tile (FENCE1, user 2026-12-19: "the fence on top, fine in places, stretched in others"): the
      catch fences above the barriers (`01_16_0_ab`, chain link 512x128 with a post at each edge; every one of its 1738
      triangles spans 3-4 u periods and v 0.25..2.5) were left out of `split_uv_periods` (`_ab` was excluded). They use
      the FakeSort material like the cutouts, and the game asks for a clamped sampler on those pages (states 0x41/0x42 =
      0), so outside 0..1 the edge column (the post) was stretched: an opaque grey wall with streaks along the panel,
      the mesh visible only where a panel's UVs were in the first period. Every FakeSort material that tiles is cut now
      (keyed cutouts, `_ab` cards and decals, graduated-alpha glass; not the `_ab` environment passes): 10830 triangles
      cut instead of 7468, LOD0 262k -> 304k, start prims within 300 m 305 -> 318. The dropped soft pieces (past 300 m,
      slivers) give nothing to the tree budget, so the trees are the same (1965, grid 7.0 m).
    - Tree grouping (user 2026-12-15: trees partly missing, partly cut): a tree is one trunk with the crown parts within
      0.6 x part width + 0.6 m of it (trunk parts merged within 0.6 m, leftovers within 1.2 m). The old "parts within
      1.2 m" split crowns into pieces that the thinning then dropped one by one. 45k parts -> ~2000 complete trees kept
      (LOD0 budget 130k -> 165k triangles, prims a frame +8 %).
    - Far LODs: vertex clustering left long thin shards (narrowest height < 0.2 cell, longest edge > 1.5 cells); they are
      dropped (LOD1 950, LOD2 1203).
    - Texture budget (20 MB, PU wants square power-of-two pages): the usage tiers sized the advertising boards, the Dunlop
      bridge and the road signs 64 px from 512 (a few hundred m2 each), and the lettering along the barriers smeared into
      stripes (user 2026-12-15: "fences stretched"). `SIGN_TEX` puts them in tier 2, at most 256 px; among equal candidates
      the one with the least used area is halved first (three little-used road pages 512 -> 256).
    - Far cutouts, every track (user 2026-12-15: far objects look like splinters, NFS4 tracks too): a box-filtered mip
      averages thin leaves and wire mesh below the alpha threshold, so distant trees and fences thinned out. The web
      renderer's hard cutout path scales alpha by 1 + 0.25 x the mip level it reads (`P_MIPCOV`, `?mipcov=0` = off).
      The difference is small on the grid view; not yet confirmed to be what the user meant.
      FAR1 (2026-12-15, user: "still there, very visible on the Nurburgring"): the splinters were the alpha test itself (binary
      pixel noise of far fences and crowns); under MSAA the cutouts now take their alpha as sample coverage
      (`docs/tasks/FAR1-far-splinters.md`, `?cuta2c=0` = the old way).
    - Trees: every crown keeps the sides the eye-point test sees, in all three OBJECT LODs (the far rows were one-sided
      facing the road, so crossed cards lost a plane seen along the straights: "cut" trees). ~25 % more draws.
  - Sky (user 2026-12-15: "the sky from Corsica, the backdrop from GT4"; Schwarzwald's clouds came out as white patches):
    `gt4_tools/gt4course/gt4_sky.py --base Canyon` (default; Corsica = `Sky/Canyon`) writes `Sky/Lemans.{fsh,bin,txt}`
    into the converter output. The base FSH is copied entry by entry, byte for byte, and only the panorama entries
    (horz, hor1, hor2) are replaced by GT4's horizon strip (section 21, tex 21_02 W->N->E + 21_03 E->S->W, 1024x64): 4x4
    panels of 64x64 (`horizon_rows` 4, slots 0..15, start angle +0x04 = 0.75 = west, band -6.2..+2.3 degrees).
    Re-encoding the cloud layers was what turned Forest's soft clouds into patches. One haze key over the lap (Canyon's
    colour 125,125,125, A 0.0052, B 0.11), the old sun. The dome curvature is raised only when the base dome's edge sits
    above 1 degree (`--dome-edge-max`): Forest's sat 7-14 degrees up (its Alps hide the gap) and needed 1.0e-3; Canyon's
    is at 0.2 and stays. Run it after `convert_track --sky-only`. The Forest version: `work/build/lemans_sky_forest/`.
  - Loading-screen and menu maps: `convert_track.py Lemans --art-only` (ART1 drawing, nfs5-track-tools
    `nfs5_track_art.py`). `tools/make_mod_layer.py --art <track-tools>/work/build/art` lays the redrawn maps of the 19 HS
    tracks over the PC install's (old drawings); without it every layer rebuild put the old ones back.
  - Converter run: `NFS4_ROOT=work/nfs4_lm convert_track.py Lemans --out work/build/lemans --ambient-from Gt1` (it rewrites
    `data/ambient/pu_bank_ids.json`: `git checkout` it), then `--sky-only` after sky changes.

## AI

User 2026-12-14: the bots did not reach top speed on the straights, gas and brake in turn. The stock planner 0040B650
aims at table x reference clamp (255 km/h) x the driver's skill +EA0 (0.60-0.78 in a Quick Race) x rubber band, so on
the Mulsanne they sat at 60-75 % of their top speed (braking on 45-59 % of the straight-line samples over 100 km/h); and
its 39-slice window (180 m) is too short to brake for the chicanes. `runtime/ext/hs_ai.cpp` `enduTarget`, endurance
tracks only (`LM_GT4_TRACKS`, default `lemans,nurburg`, converted tracks): no target on a straight (bend index 0-1), the skill fades
in from index 2 to 6, the clamp only from index 6, no skill re-roll (+EA0 = 1), and beyond the window a braking curve
(8.5 m/s^2) to each corner's speed sqrt(10 / curvature); `hs_ai_throttle` brakes harder while that curve binds. Hook
0x40BAF0 also passes the float bend index. `LM_AI=0` = stock planner (tests); knobs `LM_AI_LAT/BRAKE/LEAD/KB/FULL`.

Result (993 Turbo + similar, 4 min): Mulsanne tops 145-229 -> 240-304 km/h, straight-line braking 4-22 % (the braking
for the next corner), field progress at 170 s +8-10 %. Still: pack contacts at the chicane entries push bots into the
gravel now and then (8 cars: 7-8 visits a lap, 1-3 s each); once (5 opponents) a bot pushed onto the Mulsanne grass
rode the wall for 9 s at 156 km/h before it came back. `LM_AI_LAT=8` changed nothing measurable.

## Sand

User 2026-12-14: the gravel must slow a car very hard and spin it, so cutting is no option; other tracks untouched.
GT4's gravel traps (runway attr 3: 62k m2 in 9 zones, Dunlop, Tertre Rouge, both chicanes, Mulsanne corner, ...) are
surface 5 (dirt) in `lemans.crp`; the thin verge (attr 12, 5-8 m out along most of the lap) is grass (3), else the bots
spun out at every touch of the verge. `hs_ai.cpp` `sandStep`, called per car from `sub_00498ff0` (`pu_ext.c`) after the
stock step and walls, endurance tracks only, every car (AI and human), grounded cars only: each wheel on surface 5 takes
a quarter of a drag 5 min(1, v/8) + 0.2 v m/s^2 at its contact point (one side in the trap yaws the car into it), and the
yaw (or a sideways slide) is wound up towards 0.005 min(v, 30) rad/s; the stock step caps the rotation at 0.75 rad/s for a
bot, 2.25 for a human. Only the car's own state: the same on every machine online. User 2026-12-15: it slowed well but
spun far too much, "about 10x less": torque 0.6 -> 0.06, spin 0.05 -> 0.005, drag unchanged. Measured: all four wheels
225 -> 99 km/h, heading 0 degrees; one side 169 -> 139 km/h, 0 degrees (the bot steers it out); Dunlop 153 -> 15 km/h,
45 degrees; the chicanes 22 and -32 degrees; no wall hits. `LM_SAND_TORQUE` 0.2-0.3 gives a visible pull if wanted.
(First version, 10x: four wheels 223 -> 97 km/h; one side turned 149 degrees; Dunlop turned 351 degrees.) `LM_SAND=0` off; knobs `LM_SAND_SURF/A0/A1/TORQUE/SPIN/RATE`; debug
`LM_SAND_TEST`, `LM_SAND_MINLAT`, `SANDTRACE`; a `[sand] car N slice S: in at ...` line per visit.
Later rounds (user): x2 on 2026-12-15 (torque 0.12, spin 0.010), x1.25 on 2026-12-18 (torque 0.15, spin 0.0125,
the wind-up at most 0.375 rad/s).

## Tests

```
S=$(node -e "console.log(encodeURIComponent('player.lst,5îïðïðî.sav,îïðïðî1.hud,îïðïðî2.hud'))")
node web/tools/race_look.mjs --port 8147 --url "/?log=1&nocloud=1&save=lm2&seed=$S&env=NETTEST=quickrace,NETTEST_24H=1,NETTEST_AI=1,NETTEST_OPP=5,NETTEST_PICK=Track1.Track%3Dle%20mans,LM_MINUTES=1" \
  --seconds 120 --react 'LM1 race on|12:SHOT,21:SHOT,31:SHOT,40:SHOT,43:SHOT'
node web/tools/online_test.mjs --mode 4 --hold 75 --seed "player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud" \
  --env "NETTEST_UI=1,NETTEST_PROFILE=NetHost,NETTEST_TRACK=Le Mans,LM_MINUTES=0.5,CARLOG=10"
```

## Open

- A menu entry of its own (now: pick the Le Mans track in Quick Race / Online).
- The lap HUD shows `n/8`.
- Best lap shows the stock "no lap" values when a car has not completed one (only in short tests).
- Host-authoritative finish order online.

## Online check 2026-12-19 (user: "check the online 24 hours again, UI and settings")

- **The track list's row count** (fixed): the create screen's track list accessor (vt 005B7E80, rows from 00691D04 through
  its +24 = 004F9EF0) keeps the count it was made with (+14); the 24 hours list changes the rows under it, so it said 35
  rows over 26 tracks (rows 26..34 = Monte Carlo Circuit 1 again; since 2026-12-15: 35 over 21), and back from 24 hours a
  list cut short. `endurance_tick` now calls its method +08 (004FA660: count the rows again) after the list changes.
  Checked with `LM_NETLOG=1`: 24 hours 26 rows (Monte Carlo Circuit 1..5, the 19 converted, Le Mans, Nurburgring; all
  circuits), `NETTEST_MODE_BACK=0` (new test switch: the MODE row back after 2 s) 35 rows, the track kept, the laps row
  back.
- **The joiner's bots** (fixed, GHOST1 doc): ghosts and a reset every 5 s on the joiner.
- Checked fine: race time 3 / 10 (default) / 24 / 60 minutes reach the joiner (`LM_DURROW=0..3`); the track screen
  (location, direction, race time); Monaco 3 online: the rainy day on both, the weather the same at every hour
  (`[lm] NIGHT4 at HH h` lines, new), the tunnel dry on both, the finish on the same tick with the same order; the HUD
  (TIME LEFT / 24 HOURS, TIME UP).
- Not 24 hours: an online race with bots (PvE too) shows "record lap" top left, 02:44.00 on the host and 01:31.71 on the
  joiner on Monaco 3 (and 02:44.00 on Raceway 2); left as it is.


## AI line from the user's lap (2026-12-21)

- Recording in the web game: `?log=1&env=PATHREC=1` (PATHREC=2 every racer) writes the PC race-trace rows ("[pathrec] S,...")
  into the server's stdout; `tools/pathrec_collect.py <log>` cuts them per race; the PC tool
  `_mod/tools/atmo_editor/ai_record.make('lemans', rec=..., game=<copy>)` builds the line (convert_track.HS pointed at
  `nfs5-track-tools/work/nfs4_lm/Data/Tracks` for the vroad).
- Lab: `tools/line_lab.py` (install / run / stats / combine). TIMESCALE=<k> speeds the game's timer (runtime/pu_ext.c mono_us)
  and wall clock (win32.c host_us); LSPVAR=<name> reads racer/work/linevar/<name>.lsp for <track>0.lsp (fileio.c). x8 alone =
  ~40 s real a lap; 10-12 races side by side saturate the 28 threads (~x4.3 each); 12 at once starved 3 loads (6 s apart is fine).
- 993 Turbo 3.6 + 3 same-car bots, 3 laps, 4-6 runs a variant: the stock line median lap 301.1 s (130 rows < 25 km/h), the
  user's 289.9-292.8 s (27-34). Mixes of the two per 100-slice segment were within noise (289.5-290.0 s) with twice the stalls.
  Installed: the user's line as out/mod/.../racer/work/lemans0.lsp (the stock one kept as out/lmtest/lines/lemans0_before_userline.lsp;
  the converter output nfs5-track-tools/work/build/lemans still holds the stock line: a mod layer rebuild brings it back).
- Stalls left: slices 900-999 (all variants, ~1 spin in 15 laps), 1300, 2100-2200.
