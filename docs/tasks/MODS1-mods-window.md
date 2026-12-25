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
| New headlights | `HEADLIGHTS=0` | `pu_paint.c` `pu_head_frame`: no beams, no lamps of the others; the game's own headlight layer stays. Tracks converted from NFS4 have none, so a night of the "24 hours" is dark there |
| New car paint | `PAINT=0` | `runtime/web/r_web.c` `game_state`: the stock car shading |
| Live reflections (needs New car paint) | `CUBE=0` | `r_web.c` `cube_off`: the paint keeps the game's own fixed reflection layer; no cube faces are drawn, which also saves frame time |

Checked: the page by itself (open, switch, dependency, Save, the count on the button, a reload, a browser without storage) and the
game with each switch off, by day and by night, on the same spot.
