# MODS1: the "Mods" window of the main page (2026-12-25)

User: a button (gear + label) beside PLAY; it opens a window with switches and a Save button, for what this version adds to the
picture and a player may want to turn off: the new headlights, the live reflections, the new paint shader. More later.

- `web/src/mods.ts` `MODS`: the list. A new switch = one entry: `id`, `name`, `text`, the game's environment when it is off
  (`off`), and `needs` when it shows nothing without another one.
- `web/src/play.html` / `play.ts`: the button (it says how many are off) and the dialog. Save writes localStorage `nfs5.mods`
  (`{"<id>": false}` for each one that is off), so a new switch is on for everybody. Kept on the device, not in the account.
- `web/src/main.ts`: the game page hands `modsEnv()` to the game as its environment. `?env=` in the address still wins.

| Switch | Off | In the game |
|---|---|---|
| New headlights | `HEADLIGHTS=0` | `pu_paint.c` `pu_head_frame`: no beams, no lamps of the others; the original headlights instead (below). `main.ts` -> `renderer.ts` `BLOOM`: no glare around lamps (LAMP1's halo and streak), without its target and passes; `?bloom=` in the address still wins |
| New car paint | `PAINT=0` | `runtime/web/r_web.c` `game_state`: the stock car shading |
| Live reflections (needs New car paint) | `CUBE=0` | `r_web.c` `cube_off`: the paint keeps the game's own fixed reflection layer; no cube faces are drawn, which also saves frame time |
| HUD size (a choice, FULL1) | Normal: nothing; Large `HUD_SCALE=0.85`; Extra large `HUD_SCALE=1` | `pu_ext.c` `hud_scale` |

## New headlights off: the original headlights (2026-12-25)

User: with the switch off, the headlights lit nothing in the nights of the "24 hours"; and the glare made with the new headlights
belongs to the same switch.

- **The game's own night tracks** (Zone Industrielle, Monte Carlo) keep their own layer, as before: `00453110` adds to every
  vertex of the track up to 0x80 grey, by its place in a picture seen from above the player's car (`00452910`; `nght` in
  `Render/night.psh`, 128 x 128, 99 m ahead, 17 m to each side), less 1/8 per metre over or under the car. On while either headlight works;
  the high beams change nothing; the other cars light nothing, their lamps are their glows.
- **A night of the "24 hours"**: the converted tracks have no such layer, and Monte Carlo's stands still there (NIGHT4 keeps the
  night flag at 0). `pu_paint.c` `pu_head_old` (the player's car, the lamp bytes, `lm_night()`) -> `r_web.c` `head_cam` ->
  the vertex shader (`renderer.ts` `oldHead`): the same light per vertex, the picture as a formula (4 % off it on average), x the
  night, so it comes with the dusk. Not on the sky, the HUD and the cars (`old_head_skip`), as in the game.
- Its strength is the game's (0.5 in `oldHead`). Le Mans, with its nearly black asphalt, stays the darkest.
- Checked: nights of Landstrasse, Le Mans, Durham, Redrock, Nurburgring and Monte Carlo; L off; one headlight broken (the whole
  light) and both (dark); the dusk; the stock night of Zone Industrielle as before; two players online on Durham; no glare with the
  mod off (3840 x 2160, Nurburgring, 8 cars, two runs each: GPU 2.6 -> 1.9 ms a frame, the game thread the same within the noise).

Checked: the page by itself (open, switch, dependency, Save, the count on the button, a reload, a browser without storage) and the
game with each switch off, by day and by night, on the same spot.
