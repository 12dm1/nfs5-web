# FPS1: low frame rate on a weaker machine

Found and written by a sub-agent, checked again after the merge: see the end.

## Cause

What the player's machine was doing is not known: nothing about it was recorded. What can be shown on this PC:

1. **The automatic measures did not act on a slow 60 Hz machine.** `cube_adapt` / `draw_adapt` (runtime/web/r_web.c 1807, 1828) took "the
   game thread never waits" (under 0.2 ms) as the only sign of a thread at its limit. On a 60 Hz display a thread that needs 15-25 ms still
   waits 1-4 ms on average, so at 40 fps it kept, or even raised, the reflection's faces and the whole draw distance.
2. **The draw distance measure did nothing useful in the 24 hours mode.** It waited for "the next race" (that mode is one long race), and
   on converted NFS4 tracks it had nothing to take away. Le Mans is the heaviest track found: 190-350 thousand vertices a frame, others 45-65.
3. **Nothing reacted when the GPU was the limit.** At night the headlights and lamps cost about 3.6 times the rest of the scene's GPU time.

Creating the game is not a cause by itself: creator and joiner had the same simulation cost (27-33 ms a second), the bots' AI is cheap.

## Changed

| File | What |
|---|---|
| `runtime/web/r_web.c` | the limit is also seen on a 60 Hz display (work over 2/3 of a frame, under 58 fps) and under 20 fps; no new reflection faces then; counters for the page at the end of the Ring |
| `runtime/pu_ext.c` | the draw distance is shortened in the race itself, over ~10 s: Le Mans / Nurburgring from the long to the game's own, converted tracks to 3/4 |
| `web/src/gpu/perf.ts`, `gputime.ts` (new) | picture size steps 100/85/72/60/50 % when the GPU is the limit under 57 fps; the `[race perf]` line |
| `web/src/gpu/renderer.ts` | the scale, GPU timers, a cheaper lamp shader with the same result |
| `web/src/main.ts`, `web/src/quality.ts` | wiring; the player's own choice "high" turns the picture size measure off |
| `web/server.mjs` | `--perf-log <file>`, off by default |
| `web/tools/` | `race_perf`, `perf_scale_test`, `lamp_shader_test` (new), `prof_race` (`--server-args`) |

All measures act only under 57-58 fps. No EXE patches, no new overrides, no game data.

## Numbers

Final build against the build before, one game at a time, same cores, order A B B A, nothing else of mine running. 1080p, midnight, 8 cars.
"Slow machine" = the PC's small cores and a 60 Hz frame clock.

| Scene | Before: fps (thread ms) | After: fps (thread ms) |
|---|---|---|
| Le Mans, 24 hours, alone, 4 small cores | 58.8 / 53.6 / 54.3 (14.2 / 16.8 / 17.1) | 59.9 / 59.8 / 60.0 (8.2 / 7.7 / 6.3) |
| the same: frames over 25 ms in 25 s | 6 / 15 / 22 | 1 / 1 / 0 |
| Le Mans online, the creator, 12 small cores for both games | 24.7 / 29.1 (40.4 / 33.6) | 43.5 / 46.5 (18.9 / 17.6) |
| the same, the joiner (one run each) | 32.8 (29.4) | 39.5 (20.3) |
| fast PC, 4K, 144 Hz, gt1 | 142.5 / 142.9 (6.2 / 6.1) | 143.0 / 143.3 (6.1 / 6.3), no measure acted |
| fast PC, 4K, 144 Hz, Le Mans | 89.9 / 89.3 (11.1 / 11.2) | 88.3 / 88.8 (11.3 / 11.3), no measure acted |

Single changes (two runs each, A and B at the same time on separate cores, unless said):

- GPU limit simulated (`?gpuload=6`, 1440p): 47.3 / 39.8 fps without the picture size measure, 81.7 / 89.2 with it; it reached 72 % / 60 %.
- Lamp shader: 3.33 / 3.24 -> 2.81 / 2.56 ms GPU. `lamp_shader_test`: 25.2 million values, largest difference 0.
- Draw distance 3/4 on gt1: thread 10.5 / 10.8 -> 9.3 / 9.2 ms. Le Mans, short distance forced: 13.0 / 14.0 -> 9.1 / 8.4 ms.

**Runs not used, and why.** Before the table above I ran the same comparison as pairs beside other games. Those runs differ by up to 2x for the
same build. Several also overlapped with another series of mine on the same cores or the same port (`zon_*`, hn round 3-4, hm, hk rounds 1, 2
and 4, fk round 1) and are void. The pairs that did not overlap:

- Day, stock track, 60 Hz (hf, build before the last three edits): before 36.0 / 50.1 / 54.7 / 47.2, after 54.5 / 59.9 / 47.5 / 44.4 fps. No clear gain.
- gt1, midnight, 60 Hz (hn rounds 1-2, same earlier build): before 48.1 / 33.8, after 55.6 / 58.2 fps.
- Le Mans (fk rounds 2-4, final build): before 53.9 / 44.8 / 50.8, after 59.6 / 34.3 / 45.0 fps, so after was **slower in two of three**. The measure did
  act (vertices 199 -> 82 thousand) but the cores were slower (0.65 against 0.54 ms per simulation step). I repeated it alone for that reason; the repeat
  is the table's first row. The choice to repeat was made after seeing this result.

Tried and dropped: longer turns of the guest lock (no clear gain on small cores), less car detail (no gain).


## What a player's machine was doing: collected on the site since 2026-12-25 (user's decision)

Every race writes one `[race perf]` line to the page's own log. It is **sent only if our server is started with `--perf-log <file>`**: the site's is
(`deploy/nfs5-web.service`, /var/lib/nfs5-web/perf.log, at most 20 MB). The line: time (to the minute, added by the server), track, online role, number of cars, seconds, average fps, 1 % low, thread / GPU / page ms, display Hz,
picture size and scale, measures active, GPU vendor and family, core count, memory class, system and browser version, graphics profile.
No name, id or address in it.

## The player who complained: candidates, not proven

- A slow or throttled CPU, laptop on battery: fits the 24 hours mode being worst and the 32-47 s loading (a slow line fits the loading too).
- A weak or integrated GPU, or a laptop's browser using the integrated one: fits the night.

Ask: browser; the GPU line in chrome://gpu; laptop, and on battery or not; screen resolution and Hz; which track the 24 hours race was on;
was it as slow alone with 7 bots.

## Open

- No real weak machine was tested, no Firefox or Safari. A GPU limit was only simulated by extra load.
- On a slow machine the far track disappears earlier during the first ~20 s of a race. Not watched in motion.
- Not measured: a stock track at night, Nurburgring.

## After the merge into the working tree

`perf_scale_test`, `lamp_shader_test` (largest difference 0), `softkb_test`, `options_test`, an online race with bots and an online pursuit (2 players each): all pass.
