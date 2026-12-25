# NIGHT1: NFS4's own night light on the converted tracks

User request (2026-12-15): in the "24 hours" mode (LM2, `docs/tasks/LM1-le-mans-endurance.md`) the NFS4 tracks are only
dark at night, not lit like NFS4's own night tracks (lit polygons, light sources): "can we pick up the original light?".
Before NIGHT1 the night was only the renderer's light of the hour (`r_web.c emit_state` u[44..47] from `r_daylight()`).

## Findings

**Q1: where a converted track's light lives.** The converter bakes NFS4's vertex shading into the CRP's `df` parts, one
D3DCOLOR (BGRA bytes) per triangle corner (type bytes 3/11/19 = LOD 0/1/2). The game reads the track CRP whole
(004876E0 -> 0059F8F0; the file object's +4 is the buffer, +0Ch is 0 for this read) and keeps the archive where it was
read: 0059FB90 only fixes its offsets in place. Nothing copies `df` into vertex buffers: every frame each primitive's
colour layer reads it from the archive into the transformed vertices at [0069E0D4]+0x444:

| Address | What |
|---|---|
| `004499E0` | `LayerIndexedColour::Apply` (vtable `005B3A54`): the colour stream, per corner, every frame |
| `00453110` | `LayerVertexLight(_Opaque)@Headlights` (vtables `005B3B9C` / `005B3B70`): the same plus the headlights' light |
| `00449B70` | layer factory: sets the game's night flag `00628A28` = 1 when it makes a LayerVertexLight layer (a 13-layer night `Opaque` render mode: night gauges, night.psh, headlight vertex light) |
| `00448F00` / `00446530` | `LayerSetAlpha` / `R3DLightLayer` (cars) |

Proofs (web, Landstrasse): `NIGHTCOL_TEST=12` turns the df bytes red mid-race and the whole track (road, terrain, trees,
mirror) turns red, cars and sky not; lifting every `vt` part 2 m mid-race moves the world (vertices are read live too);
rewriting every `pr` part's material word (+4, still `0x8000xxxx` after load) mid-race changes nothing (materials and
textures are resolved at load, a texture cannot be switched there).

**Q2: day and night.** Ten NFS4 tracks have a night twin `trn.frd` (+ `trn0.qfs` textures, + `trn.ini`): Coastal (dolphin),
France, Germany, Gt1, Gt2, Gt3, Hills, Park, Snowy, Uk (Gt1, Gt2, Park: no trn0.qfs). Same blocks and slices, mostly the
same polygons with other vertex shading, plus a few night-only polygons. They match vertex for vertex through the polygons
they share (same corner positions, same texture after mapping the texture lists by tag: the night list is the day list with
a night-only texture inserted, Germany WIN2 / Coastal, France, Snowy WIND / Gt3 BEAM, and a few day-only ones left out).
Night textures are only slightly darker re-quantisations of the day ones (0.84..1.0), so the day textures stay.

**Lit windows** (Germany: 370 WIN2 polygons, flat orange): NFS4 puts them about half a metre *inside* the houses and shows
them through glass that only the night textures cut out (17 Germany wall textures gain alpha holes at night; the day ones are
opaque). As extra articles over the day CRP they render (named `OBJECT<slice>_900`) but stay hidden behind the opaque day
walls; pulled in front of the walls they cover whole facades (some are wall-sized). What works (`--windows`, verified on
Landstrasse): those 17 day textures take the night alpha (day colours kept, cut-out material like the converter's other
holey textures), the planes stay in all the time and take part in the colour blend: dark glass by day (the mean day colour
of the texels that became holes), NFS4's lit window by night. They light up through dusk without popping in. Held back:
it changes the installed CRP and FSH for every race mode and for the PC/DX11 build (dark-glass windows there, never lit),
and by day the painted glass becomes a slightly flatter dark glass with a little depth. Needs the user's OK. Texture 0067
paints its night light instead (no holes): not reproduced.

## The tool: `tools/night_colours.py`

    python tools/night_colours.py <Track> [--out <dir>] [--crp <installed crp>] [--reference <dir>] [--windows]
    python tools/night_colours.py Hometown --synthetic [--out <dir>]
    python tools/night_colours.py <Track> --slices [--synthetic] --out <dir>    # NIGHT2: only (re)write the slice table
    python tools/night_colours.py <Track> --wmap --out <dir>                    # NIGHT3: only (re)write the window maps

Runs the converter's own code (`_mod/tools/track`: `convert_track.convert_crp_only`, `nfs4_geometry.convert`) into a
scratch folder (`out/night/scratch`): (1) the day CRP as the install has it (checked byte-equal to the installed one),
(2) the same build from a day FRD whose shading is the night FRD's, matched through the shared polygons (then the exact
position, then the nearest night vertex within 1.5 m, else the day colour times the block's night/day ratio; objects by
index, then by position), no atmosphere tint. Same articles, primitives and corners: only the colours differ. Writes
`<dir>.ncl` (remove-then-write, never through a hard link). Nothing the converter writes elsewhere changes; nothing is
installed. `--reference` also builds the pure night CRP (the converter's night build) for comparison shots only.

Sidecar (little endian): `'NCL1', u32 parts, u32 colours, u32 flags (0)`; per df part (archive table order)
`u32 count, u32 crc32 of the day df bytes`; then the night colours (the df's own BGRA dwords); then (NIGHT2) `'SLIC', u32 n`,
per vroad slice `f32 x, y, z, u8 day r, g, b, u8 night r, g, b, 2 pad`: the mean day and night shading of the road surface's
vertices (FRD chunk 4) within 10 m across and 3 m up or down of the slice's point. A sidecar without it still works (the
cars then keep the hour's light). Then (NIGHT3, Coastal / France / Germany / Snowy only) `'WMAP', u32 n`, per wall texture
`char tag[4], u16 w, u16 h, w x h BGRA`: the lit window maps (below). `--slices` and `--wmap` rewrite one chunk and keep the
other; the full run writes both.

Durable output: `M:/Games/nfs5-track-tools/work/build/night/GameData/Track/*.ncl` (gitignored work folder).
`tools/make_mod_layer.py` lays them next to the layer's CRPs (`--night <dir>`, default that folder when it exists,
`--no-night`): a sidecar goes in only when its per-part CRCs still fit the layer's CRP (a rebuilt CRP needs its sidecar
made again).

    for t in Coastal France Germany Gt1 Gt2 Gt3 Hills Park Snowy Uk; do
        python tools/night_colours.py $t --out M:/Games/nfs5-track-tools/work/build/night/GameData/Track; done
    python tools/make_mod_layer.py --pc M:/Games/nfspu_nglide --art M:/Games/nfs5-track-tools/work/build/art   # + --extra ...

Rollout 2026-12-15 (every day CRP rebuilt by the converter byte-equal to the installed one; about 1 min per track):

| Track | dir | polygons matched | vertices: poly / pos / near / darkened | df parts, colours | luminance day -> night | night / day (r g b) | night-only |
|---|---|---|---|---|---|---|---|
| Dolphin Cove | dolphin | 39505 / 39512 | 38991 / 0 / 2 / 26 | 1731, 276814 | 176 -> 72 | .30 .34 .42 | WIND 165 |
| Route Adonf | france | 34299 / 35109 (2.3 % not) | 34180 / 201 / 943 / 0 | 1395, 252364 | 161 -> 65 | .33 .29 .65 | WIND 249 |
| Landstrasse | germany | 33886 / 33898 | 42216 / 18 / 9 / 5 | 1202, 239101 | 218 -> 105 | .33 .45 .70 | WIN2 370 |
| Raceway | gt1 | 29475 / 29509 | 29983 / 15 / 19 / 0 | 1144, 199093 | 134 -> 112 | .47 .88 1.17 | - |
| Raceway 2 | gt2 | 30558 / 30558 | 31580 / 4 / 0 / 0 | 1165, 208777 | 161 -> 122 | .81 .70 .76 | - |
| Raceway 3 | gt3 | 28810 / 28810 | 34597 / 14 / 0 / 0 | 1102, 208333 | 158 -> 108 | .49 .70 .74 | BEAM |
| Celtic Ruins | hills | 34979 / 34995 | 36093 / 4 / 3 / 0 | 1174, 241321 | 152 -> 99 | .61 .56 .88 | - |
| Kindiak Park | park | 33914 / 33999 | 39530 / 26 / 70 / 7 | 1406, 247735 | 182 -> 96 | .37 .51 .95 | - |
| Snowy Ridge | snowy | 38735 / 39824 (2.7 % not) | 32861 / 710 / 2082 / 0 | 1540, 277525 | 155 -> 79 | .33 .49 .61 | WIND 31 |
| Durham Road | uk | 27093 / 27093 | 30037 / 0 / 0 / 0 | 1605, 200779 | 144 -> 81 | .53 .52 .57 | - |

France and Snowy have a few night meshes that differ (their unmatched vertices all found a night vertex within 1.5 m).
The raceways' nights are floodlit (Raceway 2 barely darker than its day): NFS4's own look.

## The nine without a night: `--synthetic` (prototype, Hometown only)

Aquatica, Atlantic, Country, Empire, Hometown, Lostcany, Redrock, Rockypas, Summit have no trn.frd. `--synthetic` makes
the night colours instead, behind the same sidecar: the day shading times `SYN_FAR` = (.40, .46, .72) (the authored
nights far from lamps: Germany .31 .42 .68, Hills .54 .45 .82, Uk .51 .51 .57), lifted back towards each lamp's colour
(`SYN_NEAR` .25 + .85 x the colour, brightest channel 1) within 2.6 m per HS glow size (at least 6 m; blinking lights half)
around the track's light sources with a lit glow (`nfs4_glows.glow_ini`: trn.ini, else tr.ini; the lights the converter
turns into glow markers). Hometown: 22 lamps (20 white street lamps on one street 2.3-2.6 km in, 2 red blinkers), 1155 of
33429 vertices lit, luminance 190 -> 98. Written to `out/night/synthetic` only; not rolled out (the user decides).

## The runtime: `runtime/pu_night.c`

- `pu_night_file` (from `pu_wing.c sub_0059f8f0`, after the read): a `GameData\Track\<x>.crp` read whole -> the df parts
  found in the archive's bytes (size from the host file, magic "karT"), the day colours kept, the sidecar `<x>.ncl` read
  through `fileio_resolve_game` and checked part by part (count + CRC); parts that do not fit keep their day colour, more
  than a quarter -> off. About 1.9 MB of host memory per track (day + night copies).
- `pu_night_frame` (from `pu_pur.c`, the race HUD flush, next to `lm_hud`): k = `lm_night()` (0 by day and outside an
  endurance race, 1 at night; the LM clock), the df bytes = day + (night - day) x k, written only when k changes by 1/256
  (only during dusk and dawn) and only while the archive's magic is still there.
- `r_web.c r_night_track(k, rgb)`: the light of the hour for the track's draws (world draws that are no car paint) moves
  with k to `NIGHTCOL_LIGHT` (default 1,1,1): the night colours carry the darkness themselves. The sky and the rest keep
  the LM light; the cars see NIGHT2 below.
- Online: k comes from the race clock only, the same on every client; nothing is synced. All clients need the same layer.
- The PC/DX11 build ignores the sidecars.

### NIGHT2: the cars (user 2026-12-15, Durham Road at night: "the car is very dark and does not react to driving under the lights")

Before, a car's draws kept the LM night light (0.14 .16 .26) while the track around carried NFS4's brighter authored
night; the car's non-paint parts (wheels, cabin, glass) even took the track's raised light. Now every car (player, AI,
traffic, remote) takes the night df of the road under it:

- `pu_night.c` reads the sidecar's slice table (`[night] uk.crp: the cars' light from 839 slices: sunlit day df 198 199 236,
  at full night median 0.29 0.27 0.37`): a slice's light at full night = its road night df / the track's sunlit road day
  df (per channel the 80th percentile of the slices' day means), 0.04 .. 1.25. Looked up through a 24 m grid by the nearest
  slice (height x 2) and interpolated with its neighbour along the road. `pu_night_cars` gives the renderer every car of the
  game's car list (`CARS_L_CARS`): its drawn place and rows (+330, +364/+370/+37C) and that light x `NIGHTCOL_LIGHT`; 0 cars
  by day (k 0), without a slice table, with `NIGHTCAR=0`, in the frontend.
- `r_web.c night_car_of` (from `submit`, only while k > 0): a draw is a car's when every corner, back in the world through
  the paint camera (as WHEEL1 `wheel_corners`), lies in one car's box (1.5 m to each side, 1.5 down / 1.6 up, 3 m ahead and
  behind; of two, the one nearer the corners' middle). Such a draw's light (`emit_state`, uniform 44..46) blends from the
  hour's to the car's light by k, as the track's does to `NIGHTCOL_LIGHT`; the fog keeps the hour's light as for the track.
  Additive draws (lamps, glows), the HUD and the reflection cube are left alone. The player's headlights on the other cars
  (HEAD2) are added after it, as before.
- Not by tagging the car light layer's batches (`00446530`): the game writes no specular for the track's batches, so the
  shared transformed buffer kept a car's tags and whole underpasses took a car's light; checked against the buffer's
  colours the far cars still failed (their LODs are lit by another layer). The boxes catch every LOD, glass, wheels, cabin.
- Day: k = 0, nothing runs (pixel-identical apart from the AI's own spread). Online: positions and the race clock only.

| Switch | |
|---|---|
| `NIGHTCAR=0` | the cars keep the hour's light (NIGHT1 as it was) |
| `NIGHTCAR_LOG=1` | every 2 s: the cars, their distance to a slice, the lights' range; the renderer's car / other draw counts |
| `NIGHTCAR_TEST=1` | tests: every car's light red (which draws take it) |

| Switch | |
|---|---|
| `NIGHTCOL=0` | off (the plain LM dimming) |
| `NIGHTCOL_K=<0..1>` | tests: this blend in every race on a track with a sidecar |
| `NIGHTCOL_LIGHT=r,g,b` | the track draws' light at full night (default 1,1,1) |
| `NIGHTCOL_TEST=<s>` | tests: the df colours turn red from <s> seconds of race (the live-read proof) |
| `NIGHTCOL_LOG=1` | every file the game reads whole |

Log: `[night] germany.crp: 1202 df parts, 239101 colours at 1fed0010 (6447376 bytes), night colours for 1132, 0 not
matching the day ones`, then `night colours 0.25 at 17.7 s of race` .. `1.00` at the steps.

### NIGHT3: the lit windows (user 2026-12-15)

NFS4's night windows are separate planes about half a metre inside the houses (`WIN2` on Germany, `WIND` on Coastal,
France, Snowy: night-only textures of `trn0.qfs`, FRD chunk 9), seen through holes that only the night wall textures have
(the day ones are opaque). The day CRP has neither the planes nor the holes, so the web renderer paints the panes instead;
the CRP, the FSH, the PC build and the day stay exactly as they are.

- Tool (`window_maps`): per day wall texture whose night twin cuts holes the day one does not have (more than 1 % of it,
  and more texels clear at night than by day: Germany's iron fence 0067 is the same fence upside down at night), a window
  map of the day texture's size: the lit window's colour everywhere, alpha 255 on those texels. A texture cut away over
  half (France 0040, a white 128x128 gone at night; Snowy 0025, snow) is left out. The colour is NFS4's: the night-only
  texture's opaque texels x the planes' mean night shading.

  | Track | wall textures (pane texels) | lit window RGB |
  |---|---|---|
  | Coastal (dolphin) | 7: 0049 0051 0052 0053 0055 0056 0058 | 191 185 156 (WIND x 225 221 181) |
  | France | 9: 0011 0012 0015 0018 0020 0023 0026 0031 0098 | 193 197 147 (WIND x 227 235 170) |
  | Germany | 17: 0011 0014 0058 0059 0063 0064 0066 0084 0085 0138 0140 0141 0144 0146 0150 0152 0154 | 182 127 41 (WIN2 x 225 179 126) |
  | Snowy | 6: 0009 0043 0071 0072 0090 0091 | 181 182 188 (WIND x 213 216 218) |

  Gt3's night-only `BEAM` is light beams, no windows: none there (nor on the tracks without a night).
- Runtime: `pu_night.c windows_parse` hands the WMAP chunk of a sidecar that fits the CRP to `r_web.c r_night_windows`
  (cleared with the rest on the next track). `r_tupdate` notes every upload's DTEX name (the FSH tag, as the HZ4 animated
  textures use it); a wall whose name and shape match a map gets it, the map its own texture slot with mips (one per map,
  made at the first such upload, again after `r_treset`). While the track's k (NIGHT1's, from `lm_night()`) is above 0,
  `game_state` binds the map as a wall draw's second texture (bit 30 of the bind's paint id: `renderer.ts` binds that
  texture's colour, not a paint map) and `emit_state` passes k and the gain in x0.y, x0.z. `renderer.ts shade_` mixes the
  map's colour over the lit wall by its alpha x k after the daylight and headlights and before the fog: emissive, so the
  panes glow at night and fade in through dusk, and the fog (dimmed by the NIGHT1 fog fix) covers them in the distance like
  everything else. By day (k = 0) nothing is bound and the draws are as before. Not in the reflection cube.
- `renderer.ts` also drops cached bind groups that hold a texture id when that id is destroyed or made again (the window
  maps are cross-bound; the paint path already did this on its own uploads).
- Shots 2026-12-15 (ports 8190-8193): Germany night / dusk (k 0.5, 21:49) / day, NIGHTWIN=0 vs on; Coastal, France, Snowy
  at night, NIGHTWIN=0 vs on. Day shots identical apart from the AI's own spread.

| Switch | |
|---|---|
| `NIGHTWIN=0` | no lit windows (A/B) |
| `NIGHTWIN_GAIN=<x>` | the windows' brightness (default 1: NFS4's colour) |
| `NIGHTWIN_LOG=1` | each wall texture that gets its map |

Log: `[night] window maps: 17 (0 walls uploaded already)`, `[night] germany.crp: lit windows on 17 wall textures (gain 1.00)`.

## Not reproduced

- The game's own night flag / headlight vertex layer (`00449B70`, `00453110`): a day CRP has no LayerVertexLight render
  mode; the web headlights (HEAD1/HEAD2) light the road instead, or with them off the same light per vertex in the renderer
  (MODS1, `docs/tasks/MODS1-mods-window.md`).
- Night-only polygons as geometry: the windows are painted on the walls (NIGHT3, no parallax of the half metre deep
  plane); Gt3's light beams are not drawn. `--windows` (prototype, CRP + FSH rebuilt with the planes) stays a scratch tool.

## NIGHT4: a day for a night track (Monte Carlo; user 2026-12-18, prototype on Monte Carlo Circuit 3)

The stock Monte Carlo circuits are night tracks: the CRP's df colours are the night (street lamps, lit shop fronts), some
textures are night-painted (lit windows, neon, shop fronts: by the dump's descriptions ~17 on monaco1, ~14 on monaco3,
most shared), the sky (`Sky/Monaco<n>.fsh/.txt`, sky level "basic") is a dark dome and its `.bin` has no fog and a black
background.

- `tools/day_colours.py <crp name>`: a made day for every df corner (every part, every LOD): the sky's light by the face's
  tilt (88 92 102 x (0.75 + 0.25 n.y)) + the sun's (95 90 80 x n.L, 50 degrees up from the south west; alpha-tested
  materials two-sided); in the sun's shadow (an opaque LOD 0 triangle on the ray, the test points 0.3 m off their surface)
  the sky's light only; under a roof (a triangle straight above within 60 m: the tunnel, arcades, ceilings) the night's
  own colour, at least 0.45 x the sky's light; normals smoothed over the corners at one place within 40 degrees. Monaco 3:
  757 df parts, 132335 corners, 39.8 % in shadow, 17.7 % roofed, luminance 24 / 86 / 255 -> 67 / 108 / 255 (5th / 50th /
  95th percentile; the stock day tracks 64-98 / 98-162). Also the cars' light (SLIC) from the RD<n>C road articles: 92
  slices. The sidecar's flags bit 0 = "the colours are the day". Written to the night work folder
  (`M:/Games/nfs5-track-tools/work/build/night/GameData/Track`) and copied by hand into `out/mod/GameData/Track`:
  `make_mod_layer.py` lays sidecars only next to the layer's own CRPs, and the Monte Carlo CRPs are the clean install's
  (to do before a deploy).
- `runtime/pu_night.c`: with flags bit 0 the day and night copies swap (the blend runs from the sidecar's day to the CRP's
  night by `lm_night()`); outside a "24 hours" race such a track keeps the CRP's colours (no blend, no cars' light).
  A RefPack track (all stock ones) is unpacked by the read 0059F8F0: the file object's +0Ch is then the archive's size
  (Monaco 3: 4116480 bytes from a 1524147-byte file), the size check uses it.
- The sky: `pu_file_redirect` (new hook in `runtime/fileio.c` CreateFileA, reads only) sends `Sky\<X>.bin/.fsh/.txt` of a
  "24 hours" race (`lm_endurance_pending()`, decided as `lm_race_on` will) on a track whose `.ncl` has flags bit 0 to
  `NIGHT4_SKY` (default Atlantic: clear blue, light blue haze 0.001); the hour darkens it as on every other track.
  Redirecting the dome's `.fsh/.txt` alone (first try, Alps) drew the panorama in tiles over the dome: the night sky's
  `.bin` does not fit a MULTINORMAL sky.

Checked (`LM_TRACKS=monaco3`, Monte Carlo Circuit 3, start 12:00 / 20:30 / 01:00): noon a sunlit town under a blue sky,
the evening warm (`out/lmtest/mon1/monaco3_24h.png`, local; its 01:00 frame is from the first try, the dome alone
redirected); 01:00 with the whole Atlantic sky set (`night_atl.png`): the track's own night under a dark blue sky.
The backdrop: Atlantic's horizon strip (`horz`) is transparent, so the 24 hours Monte Carlo has no backdrop by day or
at night; the stock one (`Monaco1.fsh` horz, one 256 x 256 strip shared by all five: a lit hillside town over the sea
under a grey night sky) is lost. Wanted: a day version of it, cross-faded with the stock one by the hour (the same
machinery as the night-painted textures). Stage 2 below.

### NIGHT4 stage 2 (user 2026-12-18: "ну попробуй"): textures, backdrop, flag, lists

- **Day textures** (`tools/day_textures.py <track>`): the self-lit materials (CRP material desc `FullAmbient*`, 67 on
  Monte Carlo 3, 81 on 1) are where the night is painted. Per texture a recipe (numpy, wrapping blurs): `tower` (dark towers:
  the darkest level panes -> day glass, the next level a light facade of the frames' hue), `glass` (lit warm panes -> dark
  blue-grey glass with a little sky), `pools` (lamp cones and pools: smooth light above the row's low percentile darkened to
  it), `shop` (lit displays dimmed under a pale sky reflection), `neon` (cores pale tubes, halo the background), `lamp`
  (globes frosted grey), `decast` (the casino's gold floodlight balanced). 14-15 stay (hedges, fountains, the CASINO
  letters, plain walls). Monte Carlo 1/2/4 hold ~40 textures in their own FSH; the rest are monaco5's / monaco3's (the same
  pixels: 205 common tags identical), so the tool takes the union. Written as the sidecar's DMAP chunk (WMAP / DMAP replaced,
  the rest kept), remove-then-write into the night work folder and `out/mod`.
- **Renderer** (`r_web.c` night maps, `renderer.ts shade_`): a map has a mode; mode 1 (DMAP) is bound while k < 1 and its
  colour replaces the texture's by 1 - k (x0.w) *before* the light (lit as the texture; the texture's alpha stays). Mode 0
  (WMAP, NIGHT3's windows) as before: emissive by k after the light.
- **Backdrop** (`tools/day_sky.py <track>`): `Sky/<track>_day.bin` = Atlantic's .bin with the night sky's horizon ring
  (+04..+3B: angle, tint rotation, columns, rows 1, bottom -60, top 253, the 16 slots 0 1 2 3 3 3 3 3 102 101 0 0 100 0 0 0)
  and its 28 fog keys (both tables, Atlantic's slice numbers put thick fog banks anywhere on Monte Carlo) at their thinnest;
  `Sky/<track>_day.fsh` = Atlantic's .fsh with a 1024x1024 day `horz`: the night one's alpha bicubic x4 (hill + sea; the
  sky above transparent), a made town where the night has its lights (pastel houses with roofs and windows on terraces,
  thinning up the hill, taller blocks on the waterfront, trees, scrub, rock at the top), a hazy blue sea with the town's
  reflection; the hill softened (blur 2.4 px, fine contrast x0.5) under a haze of 0.26-0.38 (user 2026-12-18: "blur it
  or a little fog": the first backdrop was busy, speckled); the noise repeats every panel and houses wrap in panel 3 (the ring repeats it five times).
  `pu_file_redirect` takes `Sky\<X>_day.<ext>` where it exists, else NIGHT4_SKY's (the .txt: Atlantic's). The night
  backdrop (the stock 256x256 `horz`, alpha 255) is the sidecar's WMAP `horz`: by night the town's lights come back,
  emissive. The sky's textures come without a DTEX name (the texture manager's callback 004677D0 names only the track's),
  so the day backdrop carries a mark: the lowest blue bit of row 0's first 32 texels (transparent) spells NHZ4
  (`r_web.c horz_marked`, the LANE1 way).
- **Night flag**: `sub_00449b70` (OVERRIDE, gen.sh) runs the original (it sets 00628A28 = 1 while it builds a night CRP's
  headlight vertex light layers) and puts the flag back to 0 in a "24 hours" race on a track with a day sidecar: day gauges,
  no night.psh, the HEAD1 beams' night from `lm_night()` only (they lit the walls at noon). `NIGHT4_FLAG=1` keeps it.
- **Lists**: `pur_hot_pursuit_menu.cpp KeepNewTracks` also keeps a track whose `GameData\Track\<dir>.ncl` is a day
  sidecar (`pu_night_day_track`, `NIGHT4_LIST=0` off): single player and online. Which Monte Carlo circuits show depends on
  the profile (the test profile has only Circuit 3 unlocked in Quick Race).
- **Mod layer**: `make_mod_layer.py add_night` checks a sidecar without a CRP in the layer against the clean install's
  (RefPack unpacked) and lays `Sky/<track>_day.bin/.fsh` from the night folder's Sky (dry run: 5 Monte Carlo sidecars, 10
  sky files).
- Not in a "24 hours" race nothing of this is read (`not a 24 hours race: no day textures`, no sky redirect, the flag as
  the game sets it): Quick Race on Circuit 3 checked, stock night, night gauges, the stock backdrop.

Checked (Circuit 3, port 8173): `LM_TRACKS=monaco3` at 12:00 / 21:00 / 01:00 laps of shots (`out/lmtest/mon1/lap12.png`,
`lap1.png`, `bk.png`): by day light towers, day gauges, the green hillside town over the blue sea; at dusk warm; at night
the stock lit town. The 24 hours menu (`NETTEST_24H=1`): 22 tracks, Circuit 3 row 0, `LM1 race on 'monaco3': endurance`.
Log: `day textures: 52`, `window map horz on texture 7 (1024x1024)` (NIGHTWIN_LOG=1), `the game's night flag stays 0`.
Not checked: online; Monte Carlo 1, 2, 4, 5 in a race (made the same way, locked in the test profile). Known: the lamp
heads keep small cyan glows by day (as the NFS4 tracks' lamps in this mode); some day textures are rough (blotchy glass in
the arched windows, faint cones left on a few walls).

### NIGHT4 stage 3: the rainy day (user 2026-12-18)

The user drove the clear day and asked for "as Autobahn by day, Monte Carlo by night: heavy fog, no hills, a dark rainy
sky, the track darker, the windows lit". First try: Autobahn's sky (.bin/.fsh/.txt) with rain keys. The user then:
"at night the original's atmosphere broke: fast clouds, no smooth gradient; cars off the lamps near black; fog the sky,
the backdrop and the track instead; rain in the tunnel; rain 1.5 x less, fog less; the rain came and went at once with
the light". What it is now (the default; `--clear` on day_textures.py / day_sky.py makes the clear day of stage 2):

- **Sky**: the track's own (night) sky and backdrop, no `_day` files, no WMAP (`pu_file_redirect` returns 0 for a sidecar
  with flags bit 1). Drawn by `r_sky_dome`: the hour's sky light by day, 1 (the stock's) by night.
- **Weather of the hour** (`pu_lemans.c rain_at`): in from 02:30 (a part of the night before the rain), full 06:30 ..
  19:30, gone at 23:00 (smoothstep ramps, ~100 s each in a 10-minute race). By it: the mist (track `g_rain_fog` 0.005 =
  52 % at 150 m, colour 0.47 0.51 0.57 x the world light; the sky and backdrop 0.95 of the same colour, `r_mist_sky`),
  the light x(1 - 0.22 w), the track colours toward the night (`pu_night.c`: k + (1 - k) x 0.35 w: the lamps' pools stay
  on a dark day), the rain.
- **Rain**: `sub_0045a8e0` (OVERRIDE 0x45A8E0, the weather keys' rain at the car's slice) returns 0.55 x w x (1 - roof)
  itself (the stock sky has none). Roof: the sidecar's SLIC rows' first pad byte (`day_textures.py slic_roofs`: five
  points 1.2 m over each road chunk centre, a triangle above within 60 m), looked up at the player's car like the cars'
  light; Circuit 3's tunnel = 8 of 92 rows, the log `[night] NIGHT4 under a roof ... no rain`.
- **Textures**: `day_of(rain=True)`: the clear day version x0.85 crossfaded with the night texture, 0.4 of the night
  everywhere, all of it where the night is bright (smooth ramp on blurred luminance 100..175): lit windows, displays,
  neon and lamps stay on, no blotches.
- **Cars by night**: on a NIGHT4 track the cars' night light is 1 (`NIGHT4_CAR`), as the stock night (the night CRP's
  colours made them near black).

Checked (Circuit 3): 12:00 grey mist and rain, the hill gone; the tunnel dry (93-104 s of race); 03:30 start: 04:36 a
light mist on the night, 05:45 thick, 06:57 a misty dawn; 01:31 / 02:41 the stock night sky gradient and town lights, the
cars lit as in a stock night quick race. Knobs: NIGHT4_RAIN=0, NIGHT4_FOG, NIGHT4_DIM, NIGHT4_RAIN_NIGHT, NIGHT4_CAR.

Round 2 (user 2026-12-19: "at night the car is still darker than in the stock Monte Carlo; the rain is 20 % before the
dawn and 100 % a few minutes later"):

- **The car**: the paint shader lights the car from the sun in the R1 cube (`renderer.ts sunVisibility`, the sun's mask in
  the cube's alpha). Monaco's night sun is at the top of the sky (0, 12.5, 0); LM2 `lm_sun` moved it under the horizon and
  `r_daylight` drew it black at night, so the paint lost that light (car mean 65 58 41 against the stock's ~125 150 105;
  the night flag 00628A28 made no difference). Now on a rainy NIGHT4 track `lm_sun` leaves the track's sun and the sun's
  draws take the dome's light (1 at night): car 125 150 105, as the stock.
- **The ramp**: the race clock runs the dawn's hours about 3 x faster than the night's (`hours_since_start`), and the
  mist's colour was the world light's (0.05 at night, black), so the rain showed only with the dawn. Now `rain_at` is in
  from 00:30, full at 05:00 (all in before the 05:30 dawn; ~175 s of a 10-minute race, 4:57 .. 7:52), out 19:30 .. 23:00
  as before; the mist by night is the night sky's grey (0.14 0.16 0.17, `g_rain_night_rgb`, by `g_dark`; each draw's
  colour divided by its light, the shader multiplies it back); the rain's streaks by night take 0.45 (`r_rain_light`,
  the lamps' light), not the world's 0.11.

Checked: 24h 01:24 / 02:34 against the stock night (the car as the stock's); a 3-minute race from 16:00: 00:01 clear,
01:54 light haze, 03:11 / 04:28 a grey night mist with rain, 05:29 / 06:38 the dawn in a full rain; 13:23 / 14:54 the
grey rainy day, the car evenly lit.
