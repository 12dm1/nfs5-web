# TOD2: the night tool (2026-12-26)

The user: "a JS overlay tool to 1) point at the bad places of the light, 2) set the brightness of the track, the surroundings and the
cars, 3) set the night sky, the backdrops, the night's atmosphere (a thunderstorm, clouds as on the Autobahn and their speed)."

A panel over the game, live, only from a server started with `--tune <folder>`. The public site has none of it: the page asks
`/test-dev.json` (`tune`), and without the option `/night-look` and `/night-mark` do not exist. `server.mjs` loads `web/nightlook.mjs`
only with the option: `deploy/push-web.sh` does not send that file, and a server that always asked for it would not start on the site.

    node web/server.mjs --tune out/night_tool

F9 (or the tab at the right edge) opens the panel, F10 stops the picture for a mark.

## Values

One table, `runtime/pu_nlook.c` `k_def`; its block's address is the last word of the renderer's ring, the page reads the table as JSON
and writes floats. They count at night only (`lm_night`, or a track that is the game's own night); at dusk they come in with the night.

| group | what it changes | where |
|---|---|---|
| Track: road / roadside, buildings / trees and things, colour | the moon's part of the night colours, by the article's name (`RDnnnn` / `CNK`, `TERRAIN`, `WOBJ` / the rest) | `pu_night.c night_look` |
| Lamps: light of the lamps, tunnels with / without | the rest of a corner's night colour over the moon's; corners in a tunnel (the sidecar's `KIND`) | `pu_night.c night_look` |
| Stars (0 = none, the default) | 3000 fixed stars, drawn after each piece of the dome's own colours and only inside its triangles, so its clouds, the backdrop and the track cover them; not in the cars' reflections and not in the mirror (the game draws no sky there) | `r_web.c sky_stars` |
| Cars: away from lamps / under lamps | a car's light (the slice of road under it): the moon's part and the lamps' part apart; the lamps' also follows "light of the lamps" ("tunnels with lamps" under a roof). A track that is the game's own night, outside "24 hours", has no such split: the first value takes the whole car | `pu_night.c slice_light`, `r_web.c look_apply` |
| Sky: sky, its colour, backdrop, clouds (how many = alpha, brightness) | the sky pass by its layer: `0045A1A0` draws the backdrop's ring, else a dome, whose first texture is the sky, the others its clouds | `r_web.c look_apply`, hook `0045D470` |
| clouds: speed | the scroller's step (`0045ED40`), 1 = the track's; a cloud that stands still moves from 1 up | `pu_nlook.c` |
| clouds like on the Autobahn | `Sky/<track>_ab.fsh/.txt` (`tools/cloud_sky.py`): the track's own sky and backdrop, the Autobahn's two cloud layers; read when a race loads | `pu_night.c pu_file_redirect` |
| Weather: thunderstorm, rain, snow | the game's own weather keys (`0045A910`, `0045A8E0`, `0045A940`); "track's own" below 0 | `pu_nlook.c`, `pu_night.c` |
| thunderstorm | a value of ours is always the Autobahn's kind of storm (far, 0 to 5 degrees over the horizon), nearer, more often and louder as it goes up; the game's two stronger kinds flicker in one spot | `pu_nlook.c sub_0045a910` |
| lightning | the game's own flash (user 2026-12-26: "the whole track glows, make it as in the original"): a patch of the dome's colours and nothing else, no light on the track or the cars. By night the dome is dark, so the patch burns on black (`0045DF50`) and is added over the dome (`0045D470` drawn twice), 0.38 of its day light at 1; it stays between the game's steps (32 a second), which the game does not do: above 32 frames a second its flash is gone on most frames | `pu_nlook.c sub_0045df50, sub_0045d470`, `r_web.c r_sky_flash` |
| fog, its brightness | the game's fog density and colour | `look_apply` |

A track's values: `<folder>/<track>.nlk`, lines of `<key> <value>`; `night.nlk` = every track without its own. The game reads the same
files from `GameData/Track`: the folder's files copied into the mod layer make the values everybody's, without the tool.

The user's nights of 2026-12-26 are in `tools/night_look` (10 tracks); `tools/make_mod_layer.py` copies them (`--looks <folder>`). After new
values: copy `out/night_tool/*.nlk` there again. A track with "clouds like on the Autobahn" also needs its `Sky/<track>_ab.*`, which
`make_mod_layer.py` does not carry yet (no track uses them).

## Marks

F10 keeps the picture still; the bad places are clicked, a kind and a note are optional. Saved: `<folder>/marks/<n>-<track>.json`
(places, camera, the car's place, the values) and `.jpg`.

    python tools/night_marks.py out/night_tool        what each place is: the article, its size, its corners' day and night colours

## Tests

`web/tools/night_tool_test.mjs --wasm out/web_hp --mod out/mod_tod --dir <folder>` (`--off`: a server without the option has no tool).
Environment: `NLOOK="storm:1;clouds:2"` sets values, `NLOOK_CLOUDS=1` the Autobahn's clouds, `LOOKLOG=<frame>` prints a frame's sky draws.

New lifted functions replaced (`gen.sh` OVERRIDE): 45A910, 45A940, 45ED40, 45D470, 45CCF0: run `./gen.sh` before `web/build.sh`.
