# TOD1: the time of day of a race

User request (2026-12-26): a choice of the time of day in the track settings, where the direction is, single player and
online. All tracks but Zone Industrielle. Default: day, Monte Carlo: night. The NFS4 tracks have a night already ("24
hours", NIGHT1..4); the stock NFS5 tracks need one made with sense: where there is a light source (a lamp post of the
Autobahn) or a tunnel, the track stays lit.

## What the player sees

- Track screen of the quick race, the hot pursuit, the quick knockout and the online game's creator: a box "time of day"
  right of the direction, under "records...": day, night (01:00). Morning and evening were there first and were taken out
  (user: "day and night, no evening and morning").
- A day track starts on "day", a night track with a made day (the Monte Carlo circuits) on "night"; the choice is remembered
  for each of the two kinds until the page is reloaded. Zone Industrielle has the one row "night", the "24 hours" mode the
  one row "24 hours".
- An online joiner reads it behind the direction: "forward, night".
- The career, the knockout and the factory driver keep the tracks' own light.

## How it works

| What | Where |
|---|---|
| The setting: a list of strings as the direction is (constructor 004BB680, vt 005B518C), registered as `Track1.TimeOfDay` | `runtime/pu_daytime.c` `make`, `pu_daytime_tick` (every frontend frame, from `runtime/nettest.c`) |
| The boxes of `location.lay`, `locationMP.lay`, `locationQK.lay` | `tools/daytime_layouts.py` (run by `tools/make_mod_layer.py`) |
| Texts 30121..30125, 30130..30137 | `pu_daytime_string` from the 004E06D0 override (`pu_ext.c`) |
| Single player: the race setup 004ECF00 asks 004FC0B0 for the track (type 0 quick race / hot pursuit / 24 h, 1 quick knockout); returns to 004ED1DE or 004ED2BA | `pu_daytime_setup` from `pu_pur.c` |
| Online: record 1Fh of the settings table 005D1E40 (FOG, 00657A28: nothing in the game reads it), sent by the creator, kept by the server for later joiners as every setting (no server change) | `pu_daytime_record` from `pu_net.c` 004B4B80 |
| The light, sky, sun and lamps of the hour: those of the "24 hours" mode with a clock that stands still | `runtime/pu_lemans.c` (`g_hour`, `LIT`), `runtime/pu_night.c` (`lm_light_pending`) |

Record 21h (TIME, 00657A30) must not be used: 00475A60 copies it into the game's night flag 00628A28 (night textures and
layers that the day tracks do not have). The race build 004B4DA0 clears 006573E8..+3E24, so the online value is kept in a
static and taken only in the lobby stage.

On "day" on a day track (and "night" on Monte Carlo) nothing is switched on at all: the race is the one of before.

## The night of the stock tracks: `tools/stock_night.py <track>`

A sidecar `GameData/Track/<track>.ncl` as NIGHT1's: one night colour per triangle corner of the CRP's `df` parts; the CRP
stays as it is.

- **Moon**: the day's colour with half of its contrast and little of its sunny hue, x (.30 .37 .52).
- **Lamps**: every light the game draws a glow for (`ef` type 2 markers of the CRP) lights what lies in its reach and faces
  it, in its glow's colour. The Autobahn's posts reach 42 m. A corner of a big terrain triangle takes less (else one lamp
  lights a whole hill).
- **Tunnels**: a stretch of 45 m or longer under a roof of the game's own tunnel pieces (`TUN`, `SHAFT` in the article's
  name), or a roof with a lamp under it. What its road sees and faces keeps the day's own colours near the lamps (whole up
  to 26 m, gone at 48 m), not brighter than its middle. **A tunnel without lamps is dark** (user 2026-12-26: "there are
  tunnels without lamps"): two rock tunnels of Cote d'Azur, the shafts of Corsica, one in the Pyrenees. An overpass or a
  covered bridge is dark below.
- **Corners no triangle was found for** (their place is unknown: a few objects) take the moon. They kept the day's colour in
  the first version: single bright polygons everywhere (Autobahn 687, Pyrenees 276 triangles; now 0 on all eight tracks).
- **The cars** get the light of the road they stand on (`SLIC`, a point every ~6 m along the game's racing line).

    for t in autobahn alps coastal castle canyon farmland forest foothills; do python tools/stock_night.py $t; done

The files go into `<nfs5-track-tools>/work/build/night/GameData/Track` (the default `--out`), from where
`make_mod_layer.py` takes them. Three at a time at most: each needs some GB of memory.

## The cars at night

User 2026-12-26: "the car is very dark in places (Pyrenees)". The game lights a car with an ambient that it sets for every
place of the track ([006115CC]+1Ch): .13 .. .37 on the stock tracks between trees and rocks, 1 and more on the NFS4 tracks.
At night the light of the road came on top and the shaded side went black. For the run of the car light layer (00446530) the
ambient is now raised to 1 by the night and the sun ([006115CC]+90h) halved: `lm_ambient_push / pop` in `pu_lemans.c`, called
from `pu_paint.c`. Nothing changes by day, on the NFS4 tracks (ambient >= 1) and on the game's own night tracks.

## Found while testing

- Online the joiner raced by day: the setting's record comes while the list of games is still on the screen, and
  `pu_daytime_tick` cleared it there every frame. It is cleared once, when the player leaves a room.

- The next race hung at its loading screen after a race left at night (also live with "24 hours"): `pu_night_cars` ran over the last
  race's cars, whose places were garbage by then, and `(int)` of such a number is INT_MAX, so the loop over the neighbour cells never
  ended. `cell_of` checks the range; a new video mode (`pu_night_left`) switches the cars' light off until the next race's first
  frame. Fixed and deployed alone 2026-12-26 (adef733). Two races in one page, night first: 6 of 6 go on (3 with the fix alone, 3 here).

- After a night the menus' car was lit as at night (flat, no shading; user 2026-12-26). The night of the hour stayed on: the showroom's car
  goes through the same light layer 00446530 as a race's. `pu_night_left` (each video mode set) calls `lm_left`: `g_out` = no hour, no night
  until the next race's first picture.
- The game's own night flag 00628A28 (night gauges) is set by Monte Carlo and never cleared by the game. It is cleared when the menus' video
  mode is set.
- The loading picture after a night took the "sky" slider's light, because it is drawn with the sky's depth test (Normandie's 10 made it
  glare). `r_web.c` asks for a real sky layer now (`g_sky_kind`).
- A night race began with one picture of the day: the light was set by the HUD, a picture's last part. `lm_first`, before the first sky
  (0045D470).

The values of a night and the panel that sets them: `TOD2-night-tool.md`.

## Tests

`web/tools/race_look.mjs` / `online_test.mjs` with `runtime/nettest.c`:

| Switch | |
|---|---|
| `NETTEST_PICK=Track1.Track=pyr;Track1.TimeOfDay=night` | a quick race's settings (`picks`) |
| `NETTEST_ROOM=<picks>\|<picks of the next race>` | the creator's settings of every race of an online room (with `NETTEST_AGAIN`, `NETTEST_QUIT_H/J`) |
| `NETTEST_ALLTRACKS=1` | no track locked behind the career |
| `PU_TOD=0\|1`, `PU_TOD_HOUR=<h>` | day / night, this hour, for every race |
| `NETTEST_AFTER=quickrace` | opens this menu screen for 9 s after every race |
| `NIGHTLOG=1` | each video mode set, the game's night flag, a race's first picture |
| `HEAPLOG=1` (`NFSU2_HEAPSTAT=1`) | the game's memory at each video mode set (by call site) |
| `NIGHTCAR_LOG=1`, `CARLOG=1` | the cars' light, the cars' place on the track |

Logs: `[tod] race setup of type 0, race 1: night`, `[tod] online: row 1`, `[lm] TOD1 race on 'foothills' at 1.0 h`.

The names with (day) / (night), the small box, the choice of each track and the knockout's lines: `docs/research/TOD3-track-name-screens.md`.

## Release (not deployed yet)

Everything has to change in one switch: the new layouts name rows (`Track1.TimeOfDay`) that the old module does not have.

- the module (`out/web/nfs5.wasm`) and the page;
- 28 files of the data layer: 10 layouts (`tools/daytime_layouts.py`), 8 `.ncl` (`tools/stock_night.py`), 10 `.nlk` (`tools/night_look`);
- the online server (`web/online/netgather.mjs`), for the list of games.
