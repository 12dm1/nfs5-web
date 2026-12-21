# GHOST1: a respawned car is a ghost for 3 s (user 2026-12-18)

The user: after a reset to the track (R), the car should be see-through or blink for 3 seconds and nothing can crash into it,
then be as before; bots and the player alike. If at that moment another car is in the way, 0.5 s more.

## How (runtime/pu_ghost.c)

- **Start.** The game's respawn is `0040F540(car, flag, x)` (cdecl; it returns at once while `car+540` counts). Override
  (gen.sh OVERRIDE `0x40F540`): any call that moves the car (`car+330`) starts its ghost. The R key comes from `0040F740`
  (event 5, call at `0040F831`, logged as `from 40f836`); the stock 5 s stuck reset, the HS stuck reset (pu_hooks.c
  `stuck_check`) and PUR's cop respawns go through it too. Nothing calls it at the race start (checked: no ghost lines then).
- **No collisions.** The pair solve `004980D0(a, b)` (its broad phase is the loop at `00499073`) is skipped when either car
  is a ghost (`pu_ext.c` override, `pu_ghost_pair`).
- **Blink.** The car pass `004430A0` (per car of the chain `006115F0/+474`, MB1 notes) sphere-tests the car before it
  queues its draw; hook `00443124` (right after `00539480`) turns the answer to "not in view" for half of each blink, 6.8 a second
  (first 4, user: x1.7).
  That is the game's own path for a car out of view (no draw, no `+3C/+1C` calls). The own car in the cockpit view and
  in replays skips that test, so it does not blink there.
- **End.** Checked in the car's own step (hook `0041041E`): after 3 s (`GHOST_S`) the car's ground box (2.1 x 4.8 m from
  its right / forward rows `+364` / `+37C`, 0.2 m to spare, a 2D separating-axis test, height within 3 m) against every
  car's; while one overlaps, 0.5 s more.
- **Online.** Every BE car state this game sends for its own car (and the creator's for the bots) carries the ghost in bit
  7 of header byte 2. The stock code never sets header bytes 2..3 (stack garbage), so our build sets byte 2 to 0 first; PUR-W's
  siren keeps bits 0..1. A received packet (hook `0048F61E`) with LAMP-NET's mark (byte 3 of the car state, bit 2: only our
  build sets it, so a PC game's garbage is ignored) sets the remote car's ghost for 1 s, renewed by each packet.

Knobs: `?env=GHOST=0` off, `GHOST_S=<s>`, `GHOST_LOG=1` (every skipped pair solve), tests `GHOST_TEST=<s>` (the player's
car respawned at that sim time), `GHOST_ALL=1` (every car a ghost). Log lines `[ghost] car N respawned ...`, `still over
car M ...: +0.5 s`, `solid again ...`, `remote car N (slot S) a ghost / solid`.

## Checked 2026-12-18

- Raceway, 5 opponents, AI drives the player, R at 45 s: `car 0 respawned at 33.00 s (from 40f836): a ghost to 36.00 s`,
  one pair solve with car 4 skipped; the bumper shots show the car passing through the opponent "Skid".
- Chase camera, shots 1/8 s apart: the car hidden, shown, hidden, shown; `solid again at 38.03 s (a ghost 3.00 s)`.
- `GHOST_S=0.2`: `still over car 3 at 30.22 s: +0.5 s` twice, solid at 31.22 s.
- Online (`online_test.mjs --mode 0 ... --env ...,GHOST_TEST=20`): each game's own car a ghost at 20.00 s, the other game
  shows it `a ghost` at 20.11 / 20.12 s and `solid` 0.1 s after its owner. Both cars respawned on one spot and drove one line,
  so both stayed ghosts 15-17 s (the rule: while another car is in the way).

## Fix 2026-12-19: the joiner's bots

The online "24 hours" check (bots in the race): on the joiner every bot of the host was `respawned (from 40f836)` each 5 s
and a ghost 3 s of the 5. 0040F740's stuck check (the call at 40F831: car+B50 / +B4C clear, sim tick > 0x300, the car's
own speed +35C under a limit) runs there on the copies of the host's cars, which have no speed of their own (their
packets move them, +DAC), so it put each back on the road (0.9 .. 2.7 m, which the next packets took back: a twitch of
every bot every 5 s) and GHOST1 made them ghosts. Now `sub_0040f540` skips that call for a car with +DAC in a network
race (`NET_REMOTE_RESET=1`: the stock's; that car's own game resets it), and any other move of such a car starts no local
ghost (its ghost comes with its packets). Checked: online 24 hours on Raceway 2 and Monaco 3, a PvE race on Monaco 3: no
bot resets or ghosts on the joiner, `GHOST_TEST=20` still a ghost on both screens (`remote car 0 (slot 0) a ghost at
20.12 s`), the same finish on both.

