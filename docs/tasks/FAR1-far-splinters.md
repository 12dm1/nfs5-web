# FAR1: far objects as "splinters"

User (2026-12-15): "far objects look like splinters, NFS4 tracks too"; after the MIPCOV fix (LM1 "Far cutouts"): "a little
better, but the splinters on distant objects are still there, very visible on the Nurburgring".

## What they were

Race shots (1280x960, MSAA x4) on the Nurburgring (GT4), Celtic Ruins, Rocky Pass, cropped and zoomed, two consecutive frames
each: every world cutout (a keyed texture: tree crowns and NFS4 tree cards, GT4 catch fences and wire mesh, the lattice towers,
railings) went through the renderer's hard path: discard below the game's alpha reference, the rest opaque. MSAA does nothing for
that (one decision per pixel). At a distance every pixel is all leaf / all wire or all background, so:

- far fences: with MIPCOV (alpha x (1 + 0.25 x mip level)) a dark opaque band with random bright pixel holes, the track behind
  them hidden; without it a sparse dot pattern. The pattern changes from frame to frame as the camera moves;
- tree crowns and forest edges: pixel stairs and single loose pixels along every silhouette, shimmering in motion;
- lattice towers, railings: broken pixel lines.

Ruled out, with the shots and the code: depth precision (the game's z = A - B/w with near 1: the D24 step at 1 km is ~6 cm, finer
than the original Glide 16-bit W-buffer's w/4096 = 24 cm; no coplanar flicker seen), anisotropic filtering (16x already), LOD
switches (not a per-frame pattern). Thin geometry (cables, far poles: dotted lines in the sky) is MSAA-limited and the same in
both modes; it is a small part.

## Fix (web/src/gpu/renderer.ts, no wasm change)

- Under MSAA a hard cutout (the draw's uniform `hard` = 1) drawn by the plain shader takes an alpha-to-coverage pipeline: the
  pipeline is now chosen at the draw from the game's key and the draw's `hard` (`cutKey`, key bit 20; cube faces, car pages, the
  mask pass, glass, rims and LANE1 keep theirs).
- The shader's coverage (`cut_cov`): magnified (a texel over a pixel or more) the bilinear alpha ramp sharpened to one pixel at
  the 0.5 contour, `(a - 0.5) / fwidth(a) + 0.5`: crisp leaves, smooth edges; minified (2+ texels a pixel along the long axis)
  the filtered alpha itself, which for a keyed 0/1 texture is the share of the pixel's footprint the cutout covers: a far fence
  is a fine see-through veil, a far crown keeps its mass; in between a blend. MIPCOV is not applied there.
- Switches: `?cuta2c=0` = the alpha test as before; `?cutdbg=1` = those pixels magenta (magnified) / green (minified). Without
  MSAA (gfx low, phones, `?msaa=1`) the alpha test with MIPCOV stays.
- The PC wrapper has the same hard cutouts (dx11_state.cpp `HardCutoutWanted` excludes A2C): not changed.

## Results

- Same-view A/B (a test build alternated the two modes frame by frame, shot pairs of consecutive frames): far fences become a fine
  mesh veil with the track behind visible, forest and crown edges smooth, the tower lattice clean; near trees and fences unchanged
  in shape (crisp), colours equal (crown mean 51.4/69.7/30.2 vs 52.6/70.7/31.6). HUD unchanged.
- GPU time of the scene passes (timestamp queries, the two modes on alternating frames of the same run, RTX desktop):
  Nurburgring 1920x1440 1.45 ms (coverage) vs 1.47 ms (alpha test); Rocky Pass 1920x1440 0.98 vs 0.98 ms; Nurburgring 1280x960
  0.88 vs 0.81 ms (window to window noise either way). No measurable cost; the game stays CPU-bound.

## Left

- Sub-pixel geometry (cables, far poles) still breaks into dots: MSAA x4 is the limit; a data fix (the GT4 conversion) if wanted.
- Coverage from alpha needs MSAA: the low profile keeps the MIPCOV alpha test.
