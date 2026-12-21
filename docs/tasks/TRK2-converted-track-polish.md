# TRK2 — converted High Stakes tracks: polish list (2026-11-26)

User list of 2026-11-26. Status per item.

| # | Item | Status |
|---|------|--------|
| 1 | Sound drops ~100 ms in races, about once a minute (PC + Android) | done e0a5f45: the worklet's stream margin holds the longest write gap of the last 10-20 s (headless race: underruns 4/min -> 0, margin ~20 -> ~36 ms) |
| 2 | Sandbox profile "AllCarsAndTracks" (all cars, full tuning, all tracks, no career), opened by registering; online name = account name | design agreed, not started |
| 3 | Seams on gradient textures (Redrock rock-to-sand): edge texels blend with the opposite edge (wrap) | done (_mod aad1b0d): every NFS4 polygon maps a whole texture, UVs pulled in by half a texel; all 19 .crp rebuilt (reproduced byte-exact first), backup _mod/backups/TRK2-uv-20261127 |
| 4 | Converted tracks in High Stakes order | done (data, ids unchanged; _mod 157496c) |
| 5 | Sensible track records (all 19 copied Monaco1's) | done (_mod 5222549): 1/100 s (empty = 359999, 004FAE20); place 1 = 0.92 x AI6 Gt1 bot lap, names/cars/gaps from a stock ladder each |
| 6 | Blurry/pixelated NFS4 horizon: smooth x4 upscale + light blur | done (_mod 3945e49): horz 1024, bicubic premultiplied + gaussian 1 px |
| 7 | Horizon bottom vs sky dome colour (sea on Atlantica/Dolphin shows light) | done (_mod 3945e49): band down to the NFS4 strip foot (<= 45 deg below the eye), last panel row carried down; tracks without panels (Atlantica, Aquatica, Raceway 1/2) get NFS4's earth gradient; backup _mod/backups/TRK2-sky-20261127 |
| 8 | Huge draw distance: good on Coastal, bad on Snowy Ridge (far track pieces float) | done (2026-11-29): the user chose the game's own distance for every converted NFS4 track except Hometown (`runtime/pu_ext.c` sub_0044f1a0, `[draw]` log line) |
| 9 | Aquatica lamp rays opaque | done (`<additive>` bitmaps -> soft alpha, _mod 84f3378) |
| 10 | Dolphin Cove lighthouse: rotating beam opaque | done (_mod 5d16d38): animated G8 textures 200/201 soft at alpha /10 (~0.1); backup _mod/backups/LH1-beam-20261127 |
| 11 | Landstrasse (Germany) night version instead of day | done (_mod 6d57b69): converter stages trn.* + night sky tags (NIGHT_TRACKS); road line identical, so AI/walls/records stay; installed crp/fsh/env/map/Sky; backup _mod/backups/GN1-night-20261127. Night variants also exist for Coastal, France, Gt1-3, Hills, Park, Snowy, Uk |
| 12 | Night Landstrasse: headlights do not light the track | done (_mod ee1b2ec + 597db45): Opaque materials 13 layers (mt+0x20) + Industrial's RM Opaque (Headlights vertex light) + prim InfoRow slots 14/15/16 (9/10/11 broke the geometry); race shots: road ahead +15-40 levels brighter |
| 13 | Snowy Ridge clouds drawn as opaque white blobs | done (_mod SN1): ACLD (tex 25) native soft alpha /1.25 (~15 %); only snowy.fsh changed; race shot verified; backup _mod/backups/SN1-clouds-20261127. Same class: France `jcld` (tex 40) converted fully transparent -> fixed (_mod FR1, native alpha 0-79; two 40 m mist cards 34/57 m off the road at slices 366/398, not caught by the race camera; backup _mod/backups/FR1-clouds-20261127) |
| 14 | Chase camera goes into the roof of tunnels and underpasses (user 2026-12-05: "on many new tracks") | open. Seen on Lost Canyons with the far chase camera (camera 3) and the 911 Turbo (993), entering the first underpass: for about half a second the whole screen is the grey roof, then the view comes back. Clip `M:\Games\nfs5-demo-video\clips\01-hs_lost.mp4` at 5.4-6.0 s (wasm 726017b20ddb). To check: do stock tracks keep the camera under ceilings with per-slice data that the converter leaves empty (camera height / ceiling)? Which converted tracks have it (every tunnel and bridge)? |

## 8 — draw distance per track (done 2026-11-29)

Today: `DRAW_X` x2 / at least 20000 for every track (override 0044F1A0, patches/exe_v35.txt).
Plan: a table track -> multiplier (1 = stock distance), read where `DRAW_X` is applied.
User 2026-11-29: the game's own distance (x1, as the phone profile) on all 19 converted tracks except Hometown; the PU tracks and Hometown keep x2 / 20000. Checked: snowy 275 -> 275, hometown 305 -> 20000, coastal 358 -> 20000; Snowy race shots OK.
