# CTRL1: every key, button, pedal and gear can be set (2026-12-29)

Players could not rebind a gamepad or a wheel: the game's own Controllers page has ten keys of the keyboard and nothing else, and the page
read every device as a standard pad. The user's decisions: one window drawn by the page over the game, in the site's dark style, for all
devices; the whole keyboard in it; new default pad buttons and a WASD preset; direct gear keys and a clutch; phone settings without dragging buttons;
no force feedback for now. **Status: released 2026-12-29 09:37 UTC, tested on made-up devices. No real wheel, shifter or phone has been tried.**

## What the player sees

- **Controls** opens from the PLAY page (between Mods and Report a bug), from the game's Options -> Controllers, from a race's pause (button in the top left
  corner, pad Y), and from the question when a wheel is connected (once per device; in a race it waits for the pause).
- Keyboard, Gamepad, Wheel, Touch screen. A click on a box, then the key or button; two per action; a key that had other work loses it there, the line
  below says so, with Undo. Saved at once.
- **Wheel**: a set-up goes through wheel, gas, brake, clutch, shifter (H gate / up and down / automatic). Pedals and shifter may be devices of their own. Full
  lock is how far the player turned the wheel, in per cent of its whole way (the browser does not tell degrees).
- Under the open window the game goes on to its Audio tab (user 2026-12-29), so its own page of ten keys is not there when the window is shut.
- **Gears**: up / down, 1st..6th and reverse directly (gate or keys), clutch. Only with a car on manual gears.
- **Touch screen**: size, how well it is seen, sides changed, stick / two buttons (one thumb may slide between them) / the phone's lean, horn, lights, signals, map.
- Signed in: the choices are the account's (below). Keys changed in the game before are taken over the first time its page opens.

## How it works

- `web/src/controls.ts` (no DOM): table input -> action per device, `Reader` (devices), `Capture` (what was pressed), `Driver` (one answer a frame). An axis reads
  0 until it first moves: not used before that. `controls-window.ts` the window, `touch-layout.ts` the phone's buttons and the lean, `input.ts` hands the
  answer to the game (mailbox 7708.., `runtime/web/input_web.c`, `runtime/pu_controls.h`).
- `runtime/pu_ext.c pu_pad_input` puts it into the race packet 005E99DC. **All of it must go through the packet**: a replay runs the race again from
  the packets. Byte 0 bits 3..7 is an event; the game passes over the ones from 16 on: 16..23 = gear R, N, 1..6; 24..31 = the clutch in sevenths. 15 = high
  beams, which the game has without a key; not in the window (user 2026-12-29: one sees nothing of them).
- Gears: override of 00413890. The game refuses a lower gear at the red line: asked again every 6 frames.
- Clutch: override of 0049E440 (engine and gearbox, one step). Down (from 0.7) it takes the game's own way for an engine that turns nothing
  ([00628F98] = 0 for that step); 0.3..0.7 slips.
- As long as the player changed no key, the game reads the keyboard itself.
- WASD has no Ctrl: Ctrl + W closes the browser's tab and a page cannot stop that.
- The invitation line of the online overlay takes 1 / 2 (pad Back / Down) only when the player does not drive with them; else 9 / 0, then O / P.
- **Account**: `GET/PUT /cloud/controls` (`web/cloud/cloud.mjs`, in the account's file), `web/src/cloud/controls-sync.ts`. Not a file of the saves: there the newer side
  wins as a whole, and one changed key would put an old career over a newer one. Merged by parts against what both sides last had.

## Tests

Ports of other sessions are often 88xx..89xx; two games at a time (five at once: "Target crashed").

- `controls_test.mjs` the core, merging, the lean (no browser). `controls_window_test.mjs [--part account|touch]` the window.
- `controls_race_test.mjs --part clutch|gate|keys|pad|replay|replay0` a race with a made-up G29, gate and keyboard, from the game's memory. `replay`: 485 ticks compared, at most
  0.4 m apart (a tick at that speed), every gear the same.
- `options_test.mjs --part tabs|old|race|pad|wheel`, `touch_settings_test.mjs --part arrows|tilt`, `cloud_test.mjs`.
- `online_test.mjs --wheel --mode 0 --env NETTEST_UI=1 --seed "player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud"`; `overlay_test.mjs --case line --do wasd --wasm out/web`.

## Open

- Real wheels, shifters, phones (the lean's direction on an iPhone). Firefox and Safari number a wheel's axes differently: the set-up has to be done once in each.
- The Windows build was not compiled: llvm-mingw is no longer in `deps/`.
- `gen.sh` has two more overrides (00413890, 0049E440): a new lift is needed before the next build elsewhere.
