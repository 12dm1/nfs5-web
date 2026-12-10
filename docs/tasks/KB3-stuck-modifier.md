# KB3 — keyboard dead after a lost modifier key-up

Status: fixed in `web/src/input.ts` (2026-12-10), checked headless, not deployed.

## Symptom

At random, after "some action", the keyboard stops working: the car does not move, Esc and F2 do nothing. The mouse and
the page's own focus layer (KB1/KB2, pure JS) still work. Pressing Alt, Ctrl and Shift once each brings it back.

## Cause

- The game keeps its own table of held keys from window messages: WM_KEYDOWN/WM_SYSKEYDOWN `0053B450` sets
  `005DE028[scan & 7F] = 1`, WM_KEYUP/WM_SYSKEYUP `0053B6B0` clears it (both Shift slots together).
- The race's key bindings read that table through `00411C20`: **nothing while Shift (2A/36), Ctrl (1D) or Alt (38) is held**.
- The menus' key translation `00560080` takes the DirectInput state (`FUN_0055FEB0(6)`) and switches to the Ctrl or Alt
  table while one of them is down there (Esc goes to another code).
- The page's `blur` handler only cleared the DirectInput state and never sent a WM_KEYUP. Any modifier whose key-up the
  page never got stayed held for the game: Alt+Tab, Ctrl+T / Ctrl+L / Ctrl+N (the browser takes the focus),
  Win+Shift+S, a layout switch, AltGr. A key-up the system takes without a blur left the DirectInput state held too.

## Fix (`input.ts`)

- `gameDown`: the codes the game saw go down and not yet up (`gameKey` keeps it).
- `releaseGameKeys()` on window `blur` and on `visibilitychange` to hidden: a full key-up for each of them (DirectInput
  event + state + WM_KEYUP), then the DirectInput state cleared as before.
- `syncModifiers(e)` before every trusted key event: a Shift/Ctrl/Alt the game holds but the event says is not held goes
  up first. Synthetic events (pad, phone keyboard, focus layer) do not sync.
- The focus layer's "the game saw it go down, so the up goes there too" now uses `gameDown` instead of `dik`.

## Check

Scratch script (headless Chrome, `fe=0` race): hold Up, read the race packet's throttle byte `005E99DC+2` and the game's
table `005DE028`.

| case | before | after |
|---|---|---|
| plain Up | 126 | 126 |
| Alt down (synthetic) + window blur, then Up | 0, LAlt=1 | 126, LAlt=0 |
| Ctrl down (synthetic), no up, no blur, then Up | 0, LCtrl=1 | 126, LCtrl=0 |
| Alt and Ctrl pressed again, then Up | 126 | 126 |
