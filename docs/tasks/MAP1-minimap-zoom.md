# MAP1: the minimap farther out, COCK1: no glass reflection from the cockpit (user 2026-12-18)

## MAP1: the minimap shows 2.5 x more of the track

The user: "a corner shows up too late" on the minimap (bottom left). The minimap is the HUD object HTrackMap (vt 005B3248,
global 0060CA34, drawn by 00433690): an orthographic view over the player's car (00433440) of the whole track's line
(00432230 builds it from every slice), so a wider view shows more of the line ahead and behind.

- The view's width Z comes from 0041E9C0 (the HUD layout's map level +44: 185, 322, 459 or 600; +40 = 3 is another
  formula) and 00433440 scales the view by 1 / Z at 00433613. Hook 00433613: Z at [esp+64] x `MAP_ZOOM` (default 2.5,
  1 = stock). Not the knobs (tried, no change in the shot): the camera height 100.0 that 00433440 pushes at 004334F2, and
  the view's +14 (0.83).
- The cars' marks (00433110, 2nd argument: 20 in the follow mode, 60 over the whole track, 1 in HUD mode 3, times the car's
  size +3A8 / +3B0) are in the view's units, so they would shrink 2.5 x: hook 00433110 (entry, [esp+8]) x sqrt(`MAP_ZOOM`)
  keeps them at about 2/3 of their old size, visible and not merged into one.
- Code: runtime/pu_ext.c pu_map_zoom / pu_map_cars, runtime/pu_hooks.c, gen.sh HOOKS (0x433613, 0x433110; shards 0023,
  0019 regenerated). `MAPLOG=1` logs the width.
- Checked: Raceway start, shots with and without: the line reaches 2.5 x as far, the marks smaller but clear.

## COCK1: the windscreen does not shine from inside

GLASS1's reflection pass (renderer.ts fs_glass) drew the cube's reflection on the windows seen from the cockpit too.
runtime/web/r_web.c paint_uniform sets camF.w (u[27], was unused) = 1 when view 0's camera (00627F3C) is the cockpit
(1); fs_glass discards glass within 3 units of the camera then (the player's own windows; other cars' glass keeps its
reflection; the game's own reflection on that glass stays masked off as before). Checked with `?glassdbg=1` (the glass
the pass draws in magenta): before, the cockpit windscreen was all magenta; after, none, the road clear. `?glassdbg=4`
shows the test's inputs (red = cockpit, green = distance / 10: the windscreen is about 0.5 units away).
