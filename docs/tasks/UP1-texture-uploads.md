# UP1: how the pictures reach the graphics card (2026-12-27)

State: done, tested, in the evening release of 2026-12-27.

## Why

Players with Intel graphics lose the picture for good: `DXGI_ERROR_DEVICE_HUNG`, 18 reports in two days, all of them Intel Gen12 (15) and Xe-LPG
(3) under Windows; no other card has one. No such card here, so it was not reproduced.

What fits: Chrome's Dawn packs the data of `queue.writeTexture` one picture after another where the D3D12 driver says it can (toggle
`d3d12_relax_buffer_texture_copy_pitch_and_offset_alignment`, on in Chrome 154-161). Its developers: "relaxed pitch can hang some Intel GPUs"
(crbug.com/581018327): Gen12 with a driver before 32.0.101.7088, Xe-LPG with every driver so far. Chrome 159-161 keep only compressed textures from
it, ours are plain; the full workaround is Dawn 3cc310ee of 2026-12-22 (https://github.com/google/dawn/commit/3cc310ee3f687b57d306d3d855551654abbf1a77).
The menus sent 1000 to 2000 pictures (levels) a second, about 73 % of them the picture the texture already held; the start of a race up to 2100 in one submit.

What does not fit: at 17:36 UTC on 2026-12-27 the first card that is not Intel hung, AMD GCN 5 at frame 6, 19 s after the page opened, in the first menu's load (605 pictures in one
submit then); Dawn's note names Intel only. At least three hangs came during a race, where hardly a picture is sent. The build before the release of 2026-12-27 sent
the same pictures, yet the hangs per hour rose from 0.3 to 1.2 with it (9 in 7 h against 9 in 28 h of play on such cards): not explained.

## What

- `web/src/gpu/upload.ts` `Uploads`: the segment's pictures go into a buffer of ours, each at a multiple of 512 bytes with rows of a multiple of 256, then
  `copyBufferToTexture`, at most 64 (8 MB) in a submit. For such a place Dawn records the same single copy with the toggle and without it. Nothing uses `writeTexture`.
- `runtime/web/r_web.c` `upload_chain`, `C_PAINT`: a picture (or paint map) whose 64-bit sum is that of the texture's last whole one is not sent, nor are its
  levels made. A new texture and one written in part have no sum. `TEXSAME=0` sends all.
- Error reports carry `stage` (load, menu, loading, race; it always said "menu"), `track` in a race, `secs` since the page opened and `up`, the pictures sent in the
  last 8 s and the busiest second of them (`stats.where()`, `web/server.mjs` ERROR_KEYS).

## Checked

`web/tools/upload_test.mjs --wasm out/web_up --case ...`
- pixels: 658 pictures of all sizes, parts too, read back: as `writeTexture` puts them.
- walk: the first menu to a race: every copy aligned, at most 64 in a submit, no error of the card.
- same: the menus' textures with the skip and without it are equal, also after another colour and another car. One 256 x 256 texture of the main menu moves by itself.
- race: 270 textures of Lost Canyons and 265 of a night in the Pyrenees equal, half the pictures sent (7300 instead of 14600).
- lost: the card lost in the menu, while loading and in a race: the report says so, with the track.

The main menu sends 2100 pictures in 5 s instead of 10000, the page's thread takes 0.68 ms a frame there instead of 1.06 (slowed down 4 times); a race loads
and runs as before. Firefox with a window: the first menu is right. An online race of two pages (`overlay_test.mjs --case meet`) passes.

## After the release

Compare the hangs per hour of play on Gen12 and Xe-LPG (0.3 before 2026-12-27, 1.2 after), and look at `stage` and `up` of those that still come.
If they go on in races: next the frame's time queries (`gputime.ts`), off on these cards.
