# Features of the PC wrapper: what the browser build takes

Source: `M:\Games\nfspu_nglide\_mod\wrapper\src`. A feature is ported when a person has accepted it in the browser.
Status: **done** = in the build and checked by a script, **next** = the order below, **later** = wanted, not started,
**no** = not needed in the browser.

## Converted High Stakes tracks

| Feature (PC source) | Verdict | How |
|---|---|---|
| Roster, sound archives (`extended_content.cpp`, push repoints) | done | no code: the data layer gives `nfs5ext.trk`, `trackext.viv`, `zzzwzzz_mod.viv` the stock names (`tools/make_mod_layer.py`) |
| Track names (HS8, `H_GetString`) | done | override 004E06D0, `runtime/pu_ext.c` |
| Respawn guard (HS8, `H_SliceFree`) | done | override 0040F480 |
| Walls + object collisions, stock impact (HS16-19, HZ5, HZ7, `hs_corridor.cpp`) | done | override 00498FF0, `runtime/ext/hs_walls.cpp`; the crash recorder is left out |
| AI on converted tracks (AI1, AI2, AI4-6, `ai_tuning.cpp`, stuck reset of `race_trace.cpp`) | done | instruction hooks, `runtime/ext/hs_ai.cpp`; the [ai] values are constants; lap times not compared with the PC yet |
| Animated textures (HZ4, `tex_anim.cpp`, `.tan`) | done | in `r_web.c`, names from an override of 004677D0; tables load, the look is not checked |
| Animated objects, smackables (HZ2-3) | check | data-driven; look in a race whether anything is missing |
| Sound arena overrun (HS15) | done | fixed in the data on the PC (loops start at 0, banks up to 28000 samples), the layer brings them; `audio_guard.cpp` is diagnostics only |
| Sky horizon, sky-only strip (HZ1, SKY1, G9) | check | mostly data; the renderer's cutout code came with dx11z |

## Picture

| Feature | Verdict | How |
|---|---|---|
| Base renderer, fog, cutouts, guard band, UI rects, LOD bias, flares (G1-G11) | done | `r_web.c`, `renderer.ts` |
| Car LOD: LOD1 in races (L1, L3 `car_lod.cpp`) | done | hooks 0043A3B0, 0043C431, override 0043E120, size reference patch; the look is not checked |
| HUD scaling (NE1 `hud_scaling`) | done | 61 size reads patched to a virtual size in patches/exe_v35.txt, mode hooks, layout override 0041E170, font scale around the text loop; the digital-gauge option is left out |
| Draw distance, distant wheels (NE1 `detail`) | done | x2 and at least 20000 as on the PC (converted NFS4 tracks except Hometown: the game's own distance, TRK2 item 8): override 0044F1A0, far plane, object limits and wheel table in patches/exe_v35.txt; aquatica 2000 draws a frame instead of 450, 70 fps instead of 80 in headless Chrome |
| Text quality (NE1 `text`) | done | runtime/pu_text.c: glyph sheets enlarged 2x or 4x by the window's height with smooth edges, overrides 00571A10, 005722C0, 00572230 and hook 005725A5; `?env=TEXT=0` off |
| Texture detail (NE1 `detail`) | done | detection 0044E370 returns tier 3, patches/exe_v35.txt |
| Adaptive resolution, live window resize | done | the race's mode at the start: the window's real pixels (720-2160 lines), shape 4:3-32:9; afterwards the page draws the game's screen at the window's pixels whatever its size (`renderer.ts` fitTarget, menus too; new targets once the size has held 200 ms), and a window of another shape changes the race's screen mid-race at the same height once it has held 16 simulation steps (r_web.c r_reshape, pu_ext.c: the views' camera rectangles 00538DA0 made again, 00619784/005DEAC8; a camera's record goes with it, 00538D80). The HUD keeps the layout of the race start: in its two passes (00425950, 00425810) each group of pieces lying side by side in a draw moves by the third of the screen it sits on, its clip window along (r_web.c hud_groups), the views placed from the layout every frame (mirror, map: 00538DA0 from 0046744C) the same way; `?rh=<lines>` caps, `?ws=0` 4:3 |
| Frame interpolation (NE1 `framerate`) | done | runtime/pu_interp.c: the display's rate instead of 64 frames, blended cars and cameras, the simulation never sees them; 100-143 fps in headless Chrome, camera motion unevenness 1.5-3 % instead of 10 %; `?env=INTERP=0` off |
| CPU speed (compat `fast_cpu_speed`) | done | both measuring functions return a constant, patches/exe_v35.txt |
| Car reflection cube (R1, `scene_probe.cpp`) | done | runtime/pu_cube.c at hook 00468AA6: the game's own view, sky, traversal and car pass into one face of a 256 px HDR cube per frame (the PC draws six every second frame), mip chain, emissive gain and sun mask as on the PC; `?env=CUBE=0` off, `?cubelog=1` face stats |
| Car paint for every car (CP1, CAR1-2, `car_paint.cpp`, `car_shading.cpp`) | done | runtime/pu_paint.c: the page builder 00443F60 / tint blit 00444130 give a paint map per car page (R paint, G shine kept), the light layer 00446530 puts camera-space normals into the specular dword; corners the game's clipper appends past the model's vertices take the code of the model corner they copy, or of the nearest corner (r_web.c car_clip_normals); `fs_car` in `renderer.ts` is the PC `mat_shade_car` with the `[car_paint]` values of dx11z.ini (flakes, clear coat, cube reflection, sun glow); the game's own reflection pass skips painted texels. `?env=PAINT=0` off, `?paintdbg=1..6` debug views. In races and menus (not in `fe=0` direct races, which stay 640x480) |
| Light bloom + lens streak (LAMP1, browser only) | prototype | `renderer.ts`: every scene draw also writes a glow target that keeps only the additive draws (lamp/street-light glows, head/brake lights, flares), opaque draws clear it, alpha-blended ones dim it; at a present: quarter-size max+mean downsample, tight + wide Gaussian halo, a horizontal lens streak, screen-style composite. Race only (the menus' light panels are large additive walls). `?bloom=0` off, `?bloom=<k>` strength, `?bloomdbg=1/2` debug views; off with gfx low |
| Spinning wheel blur (WHEEL1, browser only) | prototype | `runtime/pu_paint.c` rim image -> paint kind 4; `pu_wheel_cars`: every car's drawn body (interpolated) + its axles in its own frame (taken while the car stands: the hubs +7EC trail the body by 1-2 steps) + 4 wheel turns; `r_web.c wheel_corners` puts each rim corner in the car's frame: side + nearer axle = the wheel, within 0.55 m of the middle = the inside (steering wheel, wipers share the image): no turn. Turn = ground spin (+70 / 15.5); hand brake = rear 0; wheel spin = rpm x gear ratio x learnt k (~0.047, samples within -20/+25 %) over the ground +10 %. `?t_wheeldbg=1` paints the turn red. `WHEELLOG=1` |
| Projected headlights (HEAD1, browser only) | prototype | the player's two low beams on every track pixel (`renderer.ts headlight`): `pu_head_frame` (front axle on the drawn body, car axes, night flag 00628A28, each lamp = the game's own lamp byte that gates its glow: R3DCar (car+74C) [+2D4] byte 0 = left headlight, 1 = right (set by the lamp updater 00439360 from car+D87 and the damage; 0043D800 draws a headlight glow only while its byte is set), high beams car+D87 bit 2; `DMGPANEL=<i>` test (car+4E4 panel i at 100)), `r_web.c head_fill` puts them (uniform 48..63) in the drawing camera's space (per camera, off >60 m = minimap). Beam: spread, vertical profile, cutoff with a kerb step-up (symmetry slider), hot spot, lens fringe, falloff, wrapped N.L, colour; high beams lift the cutoff, double the range. The game's own track headlights (LayerVertexLight@Headlights, vtables 5B3B44/5B3B70/5B3B9C slot 0) are switched to the empty 0044A0A0. `HEADLIGHTS=0` off, `HEADLOG=1` |
| Headlights on other cars + car shadows (HEAD2, browser only) | prototype | the same beams (`renderer.ts headAt`) on the cars' paint (colour lit, the lamps' GGX spot in the coat by gloss), glass (spot) and rims; not on the game's reflection pass (paint 2) nor on the player's own car. Shadows: `pu_head_boxes` sends the other cars as boxes in the player's car frame once a frame (C_HEADBOX, up to 16; hubs -0.15..+0.85 m, axles ±0.7 m, half width 0.78), `headShadow` runs each lamp's ray through them (soft over 0.3 m; the lit car's own box skipped). Tune: `hlcar`, `hlcarspec`, `hlshadow` |
| Live look tuning panel (browser only) | prototype | `web/src/gpu/tune.ts`: `?tune=1` = sliders over the game for bloom/streak/sun glow, headlights, rim blur; F8 hide, double-click = default, Copy = JSON to the clipboard; kept in localStorage; any value also as `?t_<key>=` |
| Showroom cube (FE1, `scene_probe.cpp`) | done | runtime/pu_cube.c at hooks 004D2FEA, 004D3091 and override 004D15E0: one face a menu frame from the car's spot with only that frame's location models; paint in the menus too, with the light from above and `env_hdr_menu`; checked on the Quick Race screen only |
| Light profile for phones and tablets (PERF-M1, browser only) | done | `web/src/quality.ts`: the game's own car LODs (`CARLOD=0`) and draw distance (`DRAW_X=1`), a reflection face every third frame (`CUBE_EVERY=3`), up to 720 lines, no MSAA; Coastal with 8 cars 12.5 -> 3.5 ms of game work a frame on a desktop core; localStorage `nfs5.gfx` = high / low |
| Orange peel on the clear coat (CAR2 `mat_car_coat_normal`) | done | `renderer.ts` peel_offset, strength 0.5 (the PC's ini has 0), faded out on far cars; `?peel=` on a dev server; the look is not checked |
| Track and road materials (MAT, `materials.cpp`) | later | material packs |
| MSAA (AA1) | done | 4x in `web/src/gpu/renderer.ts`, resolved before a present or a pixel read, `?msaa=1` turns it off; the PC A2C ended as the hard cutout the shader already has |
| PBR road reflections (MAT14) | later | after materials |
| HD road markings with soft edges (LANE1, browser only) | done (2 tracks) | redrawn lane textures (PC repo tools/track/lane_textures.py, marked in the low blue bits) of hometown and germany; alpha to coverage for them under MSAA (pipe bit 19, r_web.c / renderer.ts) |
| Lamp glows on the converted tracks (GLOW1) | done | track data: flare.dat records + `ef` markers of the High Stakes lights |
| Loading pictures of the converted tracks (ART1) | done | track data: FEData/TrackArt drawn like the stock ones |
| Motion blur (MB1-2) | not needed | the user's decision |
| Exact game timer (`enhanced` qpc_timer, SilentPatch) | done | overrides of the timer thread and the one-shot callback in `runtime/pu_ext.c`: 128 Hz by the clock, no lost ticks, a steady 64 simulation steps a second; the race loop waits for the tick instead of spinning; `PERFSTAT=1` logs the frame and loop timings |
| Widescreen (P0-P7, `camera_hooks.cpp`) | done | Hor+ camera, tree footprint and sky extent hooks in `runtime/pu_ext.c` (`pu_cam_*`); the race mode is 960 lines as wide as the window (`NFS5_RACE_W` from `web/src/main.ts`, 4:3 to 32:9, `?ws=0` keeps 4:3); the menus stay 4:3, the canvas element takes the mode's shape |

## Game

| Feature | Verdict | How |
|---|---|---|
| Career additions, club events (NP1 `new_profile.cpp`) | done | runtime/pu_career.c: 959, 928 GTS, GT2, GT3 Cup sold in career (1988 / 1993 / 1996-97 / 1999-2000; hooks 004F426B dealer, 004F811E used market), allowed in eight club events with twelve bots (00502FF0 new profile, 005029F0 a saved one: old profiles get it too); `?env=CAREER_CARS=0` off |
| Single player car list opens with the career shop | done | user 2026-12-02; runtime/pu_career.c, hook 004F416D: in game types 0-2 a car is in the list once the profile's career year reached its first year of sale (+1F8h), and stays; `?env=CAREER_UNLOCK=0` off |
| Bonus garage of five tuned cars (NP1) | not needed | the demo mode has its own garage |
| Demo mode of a new profile (DEMO1, browser only) | done | user 2026-12-02; runtime/pu_demo.c: after CREATEPLAYERDONE (005107A0) the screen change 004D23F0(-1) waits for the game's own yes/no window (00513920), polled on the frontend's tick (004D2B80). Yes: year 2000, every evolution trophy and Factory Driver mission done, cash 2,000,000, 22 cars through 00502270 with the OS1 full build (004ED880), trim package 1 in white; the tracks (004FBC10) and the car list follow the year. Not checked: the window by keyboard and gamepad, online with such a profile; `?env=DEMO_MODE=0` off |
| Used-car money glitch closed (ECON1) | done | user 2026-12-02; stock bug: buy a wrecked used car, repair, sell = ~18-20 % profit per car (70 of 70 cars in 1960/1980/2000). The value 004F8E50 took damage off twice (parts lose the repair price, plus table 5B7C48 -1..-26 % by condition): the table is zeroed in patches/exe_v35.txt (now 4 of 25 cars gain at most 10). Offers for the player's car (004F7E90, run at once by SELLCAR) could top the value (asking price on a good score, value +3 %): runtime/pu_career.c caps them at the value; `?env=ECON_FIX=0` lifts the cap |
| Slow CPUs: reflection and draw distance step down (PERF-MAC1) | done | user 2026-12-02, MacBook Pro 2019 on battery (Low Power Mode, 2.4 GHz): the game thread took 19-20 ms a frame (48-52 fps). runtime/web/r_web.c cube_adapt: the ~15 cubes/s floor forced 2-3 faces on a thread that was already the limit; now it needs spare time, and a limited thread draws one face every 2nd-4th frame (56-60 fps on the Mac, PC unchanged at 144 fps / 4 faces). draw_adapt: still the limit under 58 fps with the cube near its least -> the next races take the game's own draw distance (pu_ext.c draw_x, latched when the race clock 00606AC4 restarts; ~3 ms on the Mac); `DRAW_AUTO=0` off. Loading screens over the 24 MB upload area (3584x2064) go up in strips |
| 16 heavy cars load (MEM64) | done | user 2026-12-03, crash on loading: GT1 from the garage, Lost Canyons, "similar cars", 15 opponents. The game's main pool (pool 0, 24 MB, 0059E9D0 from 004A5410) ran out while the cars' texture pages were made; WINDOW_create (00535700) gave a NULL page and the tint blit 00444130 wrote through it. 64 MB in patches/exe_v35.txt (004A5420); that race leaves ~40 MB free |
| First profile of an empty save folder | done | since 8eac350 it failed ("there was an error trying to create that player"): XXhud1XX.hud opens as the game's default, so 004DE5B0 deleted a file that is not there; DeleteFileA in runtime/fileio.c now answers yes for it |
| Similar opponents in Quick Race (OS1 `opponent_similar.cpp`) | done | overrides of the accessor, `runtime/ext/opp_similar.cpp`, counts in patches/exe_v35.txt; the police part comes with the pursuit |
| Eight racers (`race_cars8.cpp`) | done | CARS1 (16 cars); for the pursuit the minimap blip read and the 5-cop permit as on the PC (patches/exe_v35.txt, PUR-W) |
| Hot pursuit (PUR1-14: `cop_ai`, `pursuit_rules`, `pursuit_radio`, `pursuit_fx`, `hot_pursuit_menu`) | check | PUR-W (user 2026-11-29, docs/tasks/PUR-W-web-pursuit.md): the PC sources in `runtime/ext/pur_*.cpp`, overrides and hooks in `runtime/pu_pur.c`; single player and online (MODE "Hot pursuit": the creator's cops synced to every client, NET2 port); police car by the field's strength (PUR14), police cars in the car list and the player as a cop (siren synced online); `?env=PURSUIT=0` off, `PUR_<key>=` the [pursuit] keys |
| Car-car collision fix (PHYS1 `collision_probe.cpp`) | done | normal gate: patches/exe_v35.txt; remote car velocity: override 004980D0; the race and the native IP race run, the feel of a hit is not checked |
| Music after focus loss (MUS1 `music_focus.cpp`) | check | byte patch; test by hiding the tab |
| Gamepad (GP1) | done | Gamepad API, standard mapping only: menus in `web/src/input.ts` (stick = cursor, A click, B/Start Esc, d-pad arrows, right stick wheel), race merged into the packet at 00413800, impact rumble from 0040F740; checked with a scripted pad (`browser_test.mjs --fakepad`), a real pad and the rumble are not |
| Touch controls, no controller setup (TC1, browser only) | done | `web/src/touch.ts`: on a touch screen, while driving (pad mode 2) and with no real pad in use for 8 s: steering stick (left), gas, brake, hand brake, gears, camera, look back, reset, pause, as a second pad merged in `input.ts` (`touchPad`); a phone vibrates on impacts and asks for full screen + landscape on the first touch; `?touch=1` forces, `?touch=0` hides. A tap on the picture is a click held 150 ms (the game misses a press and release that come together). Pads without the standard layout are read as standard ones; a notice says which pad came. The Options screen's Controllers tab is hidden (`pu_patch_read` in `runtime/pu_ext.c`: `state=hidden` in optiontabs.lay as it is read; `?env=CONTROLS_TAB=1` keeps it). Checked: `web/tools/touch_test.mjs` (CDP touches: throttle 7E, full right lock 3F, pause), `browser_test.mjs --fakepad`, the hidden tab by frames (a tap on its place changes nothing). Not checked on a real phone |

## Network

| Feature | Verdict | How |
|---|---|---|
| IP race in the runtime (WEB2n) | done (native) | browser: WebSocket relay |
| N1 entry server, race modes, host bots, net pursuit (`net_redirect`, `race_modes`, `net_host_bots`) | later | step 4, the nfsu2-web virtual LAN (docs/PLAN.md); no net pursuit |
| Accounts and cloud saves (browser only, CLOUD1) | done | login + password on the PLAY page, SaveData synced before the game and after every save, the newer wins with backups, login = online name; web/cloud, web/src/cloud, docs/tasks/CLOUD1-cloud-saves.md (with the security review) |

## Not needed in the browser

PERF5-8 (driver split locks, device recreation), PERF1-4 and HITCH1 profilers, IN1 DirectInput enumeration, CF1 Windows
compatibility fixes (`compat_fixes.cpp`: check the gameplay ones one by one), MAC1 Wine bundle, all `*_probe.cpp` and
`*_trace.cpp` diagnostics, `net_autotest.cpp` (`runtime/nettest.c` has its job), editors (run on the PC, their output is data).

## Converted tracks checked in Chrome

A 60-100 s AI race without errors: aquatica, dolphin, gt1, hometown, rockypas, snowy, summit, uk. Not run yet (the batch's own
fault, Chrome exit code 21, profile in use): atlantic, country, empire, france, germany, gt2, gt3, hills, lostcany, park, redrock.
Build the layer with `python tools/make_mod_layer.py --pc <PC mod install>`.
