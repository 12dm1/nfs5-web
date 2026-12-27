// nfs5-web WEB3: replays the frames runtime/web/r_web.c records. All drawing goes to one offscreen colour + depth pair,
// which a present blits to the canvas: a frame may take several segments.
//
// Ring (bytes): magic 0, seg_count 4, published 8, consumed 12, presents_pub 16, presents_done 20, segments 24 (32 bytes each:
// ready, cmd_words, vtx_bytes, up_bytes, has_present, cmd, vtx, up).
const C = { VIDEO: 1, TEX_CREATE: 2, TEX_DESTROY: 3, TEX_WRITE: 4, TEX_GENMIPS: 5, SCISSOR: 6, PIPE: 7, BIND: 8, UNIFORM: 9, DRAW: 10, PRESENT: 11, READRECT: 12, TARGET: 13, CUBE_MIPS: 14, PAINT: 15, HEADBOX: 16, BOTLAMP: 17 };
const VSIZE = 48, VERTEX_BUFFER = 24 << 20, UBO_ALIGN = 256, UBO_SLOTS = 65536 / 256 * 64;

import { gfxLines, gfxSamples } from '../quality';
import { tune, loadTune, mountTunePanel } from './tune';
import { GpuTimer } from './gputime';
import { RACE, type GameSide } from './perf';
import { Uploads } from './upload';

const SHADER = /* wgsl */`
struct U { screen: vec2f, alphaRef: f32, depthBias: f32, fogColor: vec4f, fogDensity: f32, fogScale: f32, hard: f32, lodBias: f32, em: vec4f,
  camR: vec4f, camU: vec4f, camF: vec4f, proj: vec4f, vp: vec4f, sun: vec4f, x0: vec4f, x1: vec4f,
  hp: vec4f, hf: vec4f, hr: vec4f, hu: vec4f };
@group(0) @binding(0) var<uniform> u: U;
// live tuning (gpu/tune.ts): h0 intensity, -, range, spread; h1 cutoff, step-up, softness, hot spot; h2 wrap, fringe, warm, day strength;
// h3 lamp height, ahead, spacing, vertical spread; w0 rim blur, sun glow, symmetry, rim debug; h4 on cars, cars' shine, shadows, -.
// nb.x: the other cars' boxes in bx (3 each, runtime/web/r_web.c head_boxes): written once a frame by C.HEADBOX
// nl.x: the other cars' lamps in bl (3 each, r_web.c bot_lamps), nl.y their strength: written once a frame by C.BOTLAMP
struct T { h0: vec4f, h1: vec4f, h2: vec4f, h3: vec4f, w0: vec4f, h4: vec4f, nb: vec4f, bx: array<vec4f, 48>, nl: vec4f, bl: array<vec4f, 18> };
@group(0) @binding(1) var<uniform> tn: T;
@group(1) @binding(0) var tx: texture_2d<f32>;
@group(1) @binding(1) var sm: sampler;
@group(1) @binding(2) var paintTx: texture_2d<f32>;
@group(1) @binding(3) var sm2: sampler;
@group(2) @binding(0) var cubeTx: texture_cube<f32>;
@group(2) @binding(1) var cubeSm: sampler;
struct VI { @location(0) pos: vec4f, @location(1) uv: vec2f, @location(2) color: vec4f, @location(3) spec: vec4f, @location(4) rect: vec4f };
struct VO { @builtin(position) pos: vec4f, @location(0) uvq: vec3f, @location(1) color: vec4f, @interpolate(flat) @location(2) rect: vec4f,
  @location(3) aux: vec4f, @location(4) nrm: vec4f, @interpolate(linear) @location(5) ray: vec3f };
fn finite(x: f32) -> bool { return x == x && abs(x) < 1e30; }
// MODS1: the original game's headlights, with the new ones off (runtime/web/r_web.c head_cam: hf.xyz 0; the player's car at hp.xyz, its
// right hr, up hu, forward in hp.w hf.w hr.w; the night hu.w). As the game's night tracks do it (00452910): a grey light of up to a half
// added to each vertex's colour by its place in a picture seen from above, 99 m ahead and 17 m to each side (Render/night.psh; here a
// formula that fits it to 4 %), less with the height over or under the car.
fn oldHead(P: vec3f) -> f32 {
  let d = P - u.hp.xyz;
  let x = abs(dot(d, u.hr.xyz)); let y = abs(dot(d, u.hu.xyz)); let z = dot(d, vec3f(u.hp.w, u.hf.w, u.hr.w));
  let e = (z - 47.2) / 13.8;
  let m = min(min(0.09 * z - 0.03, 0.036 * (99.8 - z)), (18.4 - e * e - x) / 9.1);
  return max(clamp(m, 0.0, 1.0) - 0.125 * y, 0.0) * 0.5 * u.hu.w;
}
fn oldHeadOn() -> bool { return u.hu.w > 0.0 && dot(u.hf.xyz, u.hf.xyz) < 0.5; }
@vertex fn vs(i: VI) -> VO {
  var o: VO;
  let ndc = vec2f(i.pos.x / u.screen.x * 2.0 - 1.0, 1.0 - i.pos.y / u.screen.y * 2.0);
  let z = i.pos.z + u.depthBias * (1.0 - i.pos.z);
  o.pos = vec4f(ndc, clamp(z, 0.0, 1.0), 1.0);
  var q = 1.0;
  if (finite(i.pos.w) && i.pos.w > 0.0) { q = i.pos.w; }
  o.uvq = vec3f(i.uv * q, q);
  o.color = i.color.bgra;
  o.rect = i.rect;
  // a carrier of the car page's UVs (r_web.c, the game's reflection pass over a car page)
  o.aux = vec4f(i.rect.xy * q, q, 0.0);
  if (i.rect.w == 7.0) { o.rect = vec4f(0.0); }
  // car normals in the specular dword, one byte per axis (runtime/pu_paint.c), x q for perspective
  let sp = i.spec * 255.0;
  if (sp.x >= 1.0) { o.nrm = vec4f((((sp.xyz - 1.0) / 254.0) * 2.0 - 1.0) * q, 1.0); } else { o.nrm = vec4f(0.0); }
  let su = (i.pos.x - u.vp.x) / select(1.0, u.vp.z, abs(u.vp.z) > 1e-6);
  let sv = (i.pos.y - u.vp.y) / select(1.0, u.vp.w, abs(u.vp.w) > 1e-6);
  o.ray = vec3f((su - u.proj.z) / select(1.0, u.proj.x, abs(u.proj.x) > 1e-6), -(sv - u.proj.w) / select(1.0, u.proj.y, abs(u.proj.y) > 1e-6), -1.0);
  if (oldHeadOn()) { o.nrm = vec4f(select(oldHead(o.ray / q) * q, 0.0, q == 1.0), 0.0, 0.0, 0.0); }      // the track has no normals here
  return o;
}
// LM1 day/night (runtime/pu_lemans.c -> r_web.c r_daylight): x1.xyz = the light of the hour on this draw (world or sky), x1.w = on
// TOD2: x1.w = also the alpha of a cloud draw (1 = as it is)
fn dayl() -> vec3f { return select(vec3f(1.0), u.x1.xyz, u.x1.w > 0.0); }
fn fog(rgb: vec3f, q: f32) -> vec3f {
  if (u.fogColor.w <= 0.0) { return rgb; }
  let w = 1.0 / max(q, 1e-6);
  let f = clamp((1.0 - exp(-u.fogDensity * w)) * u.fogScale, 0.0, 1.0);
  return mix(rgb, u.fogColor.rgb * dayl(), f);
}
const LANE_A2C = false;
// MIPCOV (2026-12-15): a cutout keeps its coverage in the far mips. A box-filtered mip averages a thin leaf, a branch or a wire mesh
// below the alpha threshold, so a distant tree or fence thinned into sparse splinters on every track (stock, NFS4, GT4). The
// cutout's alpha grows with the mip level it reads, x(1 + P_MIPCOV * level) (B. Golus, "Anti-aliased alpha test"); 0 = off.
// Since FAR1 only for the alpha test (no MSAA, or ?cuta2c=0).
const P_MIPCOV = 0.25;
fn mip_level(g: vec2f, levels: u32) -> f32 {
  let lx = length(dpdx(g)); let ly = length(dpdy(g));
  let lod = log2(max(max(min(lx, ly), max(lx, ly) / 16.0), 1e-6)) + u.lodBias;      // the sampler's anisotropy 16
  return clamp(lod, 0.0, f32(levels) - 1.0);
}
// FAR1 (2026-12-15): under MSAA a world cutout's alpha is its sample coverage (an alpha-to-coverage pipeline, renderer.ts cutKey).
// The alpha test made every far tree, fence and wire mesh binary pixel noise that changed from frame to frame (the "splinters").
// Magnified (a texel over a pixel or more): the bilinear ramp sharpened to one pixel at the 0.5 contour, crisp leaves with smooth
// edges. Minified (2+ texels a pixel along the long axis): the filtered alpha itself, which for a keyed 0/1 texture is the share of
// the footprint the cutout covers: a far fence is a fine veil, a far crown keeps its mass. CUT_DBG 1: magnified magenta, minified green.
const CUT_A2C = false;
const CUT_DBG = 0;
fn cut_cov(a: f32, g: vec2f) -> f32 {
  let major = max(length(dpdx(g)), length(dpdy(g)));
  let sharp = clamp((a - 0.5) / max(fwidth(a), 1e-4) + 0.5, 0.0, 1.0);
  return mix(sharp, clamp(a, 0.0, 1.0), clamp(log2(max(major, 1e-6)), 0.0, 1.0));
}
fn shade(i: VO) -> vec4f { return shade_(i, false); }
// cov: the pipeline turns a world cutout's alpha into coverage (fs only; a cube face and the mask pass keep the alpha test)
fn shade_(i: VO, cov: bool) -> vec4f {
  var uv = i.uvq.xy / i.uvq.z;
  let dim = vec2f(textureDimensions(tx, 0));
  let g = uv * dim;
  let lvl = mip_level(g, textureNumLevels(tx));
  if (i.rect.z > i.rect.x && i.rect.w > i.rect.y) {
    let half_ = 0.5 / dim;
    let lo = i.rect.xy + half_; let hi = i.rect.zw - half_;
    if (lo.x <= hi.x && lo.y <= hi.y) { uv = clamp(uv, lo, hi); } else { uv = 0.5 * (i.rect.xy + i.rect.zw); }
  }
  if (u.hard > 0.5 && !(i.rect.z > i.rect.x)) {
    let h = 1.5 / dim;
    uv = clamp(uv, h, vec2f(1.0) - h);
  }
  var t = textureSampleBias(tx, sm, uv, u.lodBias);
  // NIGHT4: a night track's day texture (runtime/web/r_web.c night maps, mode 1) in paintTx for the texture's colour by
  // 1 - the night (x0.w), lit as the texture; the texture's own alpha stays
  if (u.x0.w > 0.0) { let dm = textureSampleBias(paintTx, sm, uv, u.lodBias); t = vec4f(mix(t.rgb, dm.rgb, u.x0.w), t.a); }
  var r = t * i.color;
  r = vec4f(r.rgb * dayl(), select(r.a, min(r.a * u.x1.w, 1.0), u.x1.w > 0.0));
  if (dot(u.hf.xyz, u.hf.xyz) > 0.5) { r = vec4f(r.rgb + t.rgb * headlight(i), r.a); }
  else if (oldHeadOn()) { r = vec4f(min(r.rgb + t.rgb * i.nrm.x / i.uvq.z, max(r.rgb, t.rgb)), r.a); }      // the vertex colour stops at white
  // NIGHT3: a converted NFS4 track's lit windows (runtime/web/r_web.c night windows): the wall's window map in paintTx (the lit
  // window's colour, alpha on the panes) over the lit wall by the night x0.y, x the gain x0.z; emissive, the fog below dims it
  if (u.x0.y > 0.0) { let w = textureSampleBias(paintTx, sm, uv, u.lodBias); r = vec4f(mix(r.rgb, w.rgb * u.x0.z, w.a * u.x0.y), r.a); }
  // LANE1: a road marking keeps its alpha, the pipeline turns it into sample coverage
  if (LANE_A2C && u.hard > 1.5) { return vec4f(fog(r.rgb, i.uvq.z), r.a); }
  // FAR1: a world cutout's coverage
  if (cov && u.hard > 0.5) {
    let c = cut_cov(r.a, g);
    if (CUT_DBG == 1) { return vec4f(mix(vec3f(1.0, 0.0, 1.0), vec3f(0.0, 1.0, 0.0), clamp(log2(max(max(length(dpdx(g)), length(dpdy(g))), 1e-6)), 0.0, 1.0)), c); }
    return vec4f(fog(r.rgb, i.uvq.z), c);
  }
  if (u.hard > 0.5) { r.a *= 1.0 + P_MIPCOV * lvl; }
  if (u.alphaRef > 0.0 && r.a < u.alphaRef) { discard; }
  if (u.hard > 0.5) { r.a = 1.0; }
  return vec4f(fog(r.rgb, i.uvq.z), r.a);
}
// HEAD1: the player's headlights as two projector beams on what the track draws, HEAD2 on the cars' paint, glass and rims
// (runtime/web/r_web.c head_fill: the front axle's middle in camera space hp.xyz, the car's forward hf, right hr, up hu; the lamps
// hp.w (left), hf.w (right), high beams hr.w, the night hu.w). The pixel back in camera space (ray x depth 1/q). A beam: wide falloff
// + a hot spot under a sharp cutoff that steps up to the kerb side (a European low beam), a blue lens fringe on the cutoff line,
// 1/(1 + (d/range)^2), wrapped N.L. x: the light (x N.L), y: the fringe (x N.L), z: the light alone (the cars' shine).
fn beam(P: vec3f, N: vec3f, L0: vec3f, hi: f32) -> vec3f {
  let d = P - L0;
  let f = dot(d, u.hf.xyz);
  if (f < 0.3) { return vec3f(0.0); }
  let h = dot(d, u.hr.xyz) / f;
  let v = dot(d, u.hu.xyz) / f;
  // the kerb-side step-up: European asymmetric (right side only) .. mirrored to both sides (tn.w0.z symmetry); high beams lift the
  // cutoff above the horizon
  let kick = mix(clamp(h, 0.0, 0.35), clamp(abs(h), 0.0, 0.35), tn.w0.z) * tn.h1.y;
  let cut = tn.h1.x + kick + hi * 0.05;
  // FPS1: far above the cutoff nothing is left, the fringe either (exp(-16))
  let z = (v - cut) / max(tn.h1.z, 0.002);
  if (z > 4.0) { return vec3f(0.0); }
  let mask = smoothstep(cut + tn.h1.z, cut - tn.h1.z, v);
  let w = max(tn.h0.w, 0.01);
  // the vertical profile: a low beam's light sits just under the cutoff (the far road); the road under the bumper (far below
  // it) gets only the spill, so the near road does not burn white
  let vb = max(tn.h3.w, 0.005);
  let dv = cut - v;
  let vert = mix(0.12, 1.0, exp(-dv * dv / (2.0 * vb * vb)));
  let spread = exp(-h * h / (2.0 * w * w)) * vert;
  let hv = v - (cut - 0.03);
  let hot = exp(-(h * h) / (2.0 * 0.09 * 0.09) - hv * hv / (2.0 * 0.02 * 0.02)) * tn.h1.w;
  let fringe = exp(-z * z) * spread * tn.h2.y * 0.35;
  let d2 = dot(d, d);
  let rng = tn.h0.z * (1.0 + hi);
  let att = 1.0 / (1.0 + d2 / max(rng * rng, 1.0));
  let L = -d * inverseSqrt(max(d2, 1e-4));
  let ndl = clamp((dot(N, L) + tn.h2.x) / (1.0 + tn.h2.x), 0.0, 1.0);
  let e = (spread + hot) * mask * att;
  return vec3f(e * ndl, fringe * att * ndl, e);
}
// HEAD2: the share of a lamp's light (Ll, in the car's frame: right, up, forward from the axle) that reaches Pl past the other cars'
// boxes: the metres the ray runs inside a box, soft over the first 0.3 m (the box's edges). A box that holds Pl (with 0.25 m around
// it) is the lit car's own: skipped.
fn headShadow(Pl: vec3f, Ll: vec3f) -> f32 {
  let n = min(i32(tn.nb.x), 16);
  let D = Pl - Ll;
  let len = length(D);
  let lo = min(Pl, Ll); let hi = max(Pl, Ll);
  var vis = 1.0;
  for (var k = 0; k < n; k++) {
    let c = tn.bx[3 * k];
    // FPS1: a box that cannot touch the ray (4 m from the middle holds every box of pu_head_boxes): most of them, for most pixels
    if (any(c.xyz < lo - vec3f(4.3)) || any(c.xyz > hi + vec3f(4.3))) { continue; }
    let ax = tn.bx[3 * k + 1]; let ay = tn.bx[3 * k + 2];
    let az = cross(ax.xyz, ay.xyz);
    let e = vec3f(c.w, ax.w, ay.w);
    let rp = Pl - c.xyz;
    if (all(abs(vec3f(dot(rp, ax.xyz), dot(rp, ay.xyz), dot(rp, az))) < e + vec3f(0.25))) { continue; }
    let ro = Ll - c.xyz;
    let o = vec3f(dot(ro, ax.xyz), dot(ro, ay.xyz), dot(ro, az));
    var dd = vec3f(dot(D, ax.xyz), dot(D, ay.xyz), dot(D, az));
    dd = select(dd, vec3f(1e-6), abs(dd) < vec3f(1e-6));
    let t1 = (-e - o) / dd; let t2 = (e - o) / dd;
    let tmin = min(t1, t2); let tmax = max(t1, t2);
    let a = max(max(max(tmin.x, tmin.y), tmin.z), 0.0);
    let b = min(min(min(tmax.x, tmax.y), tmax.z), 1.0);
    vis *= 1.0 - smoothstep(0.0, 0.3, (b - a) * len);
    if (vis < 0.01) { break; }
  }
  return vis;
}
// the warm / xenon tint of the beams
// LAMPCOL: a car's own lamp colour (runtime/pu_paint.c lamp_col: its headlight glow's, 0xRRGGBB in a float; 0 = not known). The
// stock warm glow fff2a8 (all the cars but the 996's xenon) keeps the tuned colour (hlwarm); another colour moves it by its ratio
// to fff2a8, the brightness kept. The player's in tn.nl.z, each other car's in its lamp entry's up.w.
fn glowRGB(p: f32) -> vec3f {
  let ci = u32(p);
  let c = vec3f(f32((ci >> 16u) & 255u), f32((ci >> 8u) & 255u), f32(ci & 255u)) / 255.0;
  return max(c, vec3f(0.05));
}
fn lampTint(p: f32) -> vec3f {
  let base = tuneCol();
  if (p < 0.5) { return base; }
  let t = base * glowRGB(p) / vec3f(1.0, 0.949, 0.659);
  let w = vec3f(0.299, 0.587, 0.114);
  return t * (dot(base, w) / max(dot(t, w), 0.01));
}
// the other cars' lamps' colour at the last botLamps / botCar call, mixed by what each lamp gave
var<private> g_bt: vec3f = vec3f(1.0, 0.97, 0.9);
fn headCol() -> vec3f { return lampTint(tn.nl.z); }
fn tuneCol() -> vec3f {
  let warm = tn.h2.z;
  return select(mix(vec3f(1.0, 0.97, 0.9), vec3f(1.0, 0.82, 0.55), -warm), mix(vec3f(1.0, 0.97, 0.9), vec3f(0.82, 0.9, 1.0), warm), warm >= 0.0);
}
// both lamps at P (camera space) with the normal N: rgb the light, w the shine (a GGX spot of the lamp in the surface, rough, ks its
// strength; 0 = none). Nothing on the player's own car for the cars' draws (from the axle: -6 .. +1.2 m, 1.1 m to the sides).
fn headAt(P: vec3f, N: vec3f, V: vec3f, ks: f32, rough: f32) -> vec4f {
  if (dot(u.hf.xyz, u.hf.xyz) < 0.5) { return vec4f(0.0); }
  let dP = P - u.hp.xyz;
  let Pl = vec3f(dot(dP, u.hr.xyz), dot(dP, u.hu.xyz), dot(dP, u.hf.xyz));
  if (ks > 0.0 && Pl.z < 1.2 && Pl.z > -6.0 && abs(Pl.x) < 1.1 && Pl.y > -0.2 && Pl.y < 1.6) { return vec4f(0.0); }
  // each lamp as the car has it (the game's lamp byte: on, broken or switched off = 0; high beams), by day and at night alike
  let hi = u.hr.w;
  var acc = vec3f(0.0);
  for (var l = 0; l < 2; l++) {
    let sd = select(1.0, -1.0, l == 0);
    let on = select(u.hf.w, u.hp.w, l == 0);
    if (on <= 0.0) { continue; }
    let Ll = vec3f(sd * 0.7 * tn.h3.z, tn.h3.x, tn.h3.y);
    let L0 = u.hp.xyz + u.hr.xyz * Ll.x + u.hu.xyz * Ll.y + u.hf.xyz * Ll.z;
    let b = beam(P, N, L0, hi);
    if (b.x + b.y + b.z * ks < 1e-4) { continue; }
    var sh = 1.0;
    if (tn.h4.z > 0.0) { sh = mix(1.0, headShadow(Pl, Ll), tn.h4.z); }
    var sp = 0.0;
    if (ks > 0.0) {
      let L = normalize(L0 - P); let H = normalize(V + L);
      let nl = max(dot(N, L), 0.0); let nv = max(dot(N, V), 0.001);
      sp = b.z * ks * D_GGX(max(dot(N, H), 0.0), rough) * fresnel(vec3f(0.04), max(dot(V, H), 0.0)).x / (4.0 * nv * nl + 0.001) * nl;
    }
    acc += vec3f(b.x, b.y, sp) * (sh * on);
  }
  // hu.w: the night, 0..1 (the game's night flag 00628A28 = 1; LM1's hour fades it in, pu_lemans.c g_dark); by day the
  // switched-on beams light at tn.h2.w of their night strength, and between the two in step with the dark (a 0/1 switch here
  // made them jump to full at the first dusk, user 2026-12-15)
  let s = mix(tn.h2.w, 1.0, clamp(u.hu.w, 0.0, 1.0)) * tn.h0.x;
  return vec4f((headCol() * acc.x + vec3f(0.35, 0.55, 1.0) * acc.y) * s, acc.z * s);
}
fn headlight(i: VO) -> vec3f {
  // FPS1: every lamp off (a day race): nothing to add, and this runs for every pixel of the track
  if (u.hp.w + u.hf.w <= 0.0 && tn.nl.x < 0.5) { return vec3f(0.0); }
  let q = max(i.uvq.z, 1e-6);
  let P = i.ray / q;
  let Nx = cross(dpdx(P), dpdy(P));
  if (i.uvq.z == 1.0 || dot(Nx, Nx) < 1e-12 || -P.z > 200.0) { return vec3f(0.0); }
  var N = normalize(Nx);
  if (dot(N, P) > 0.0) { N = -N; }
  let bl = botLamps(P, N);
  return headAt(P, N, -normalize(P), 0.0, 1.0).rgb + g_bt * bl;
}
// LAMP2: the other cars' headlights at night (runtime/pu_paint.c pu_bot_lamps: up to 6, the nearest, in the player's car frame; both
// lamps as one pool, one lamp's pool on its side at half strength, broken or switched off: none). The player's low beam made cheap:
// its spread, cutoff, vertical profile and range, no hot spot, fringe, shine or shadows. Only on what headlight() lights (the track,
// the rims).
fn botLamps(P: vec3f, N: vec3f) -> f32 {
  let n = min(i32(tn.nl.x), 6);
  if (n == 0) { return 0.0; }
  let dP = P - u.hp.xyz;
  let Pl = vec3f(dot(dP, u.hr.xyz), dot(dP, u.hu.xyz), dot(dP, u.hf.xyz));
  let Nl = vec3f(dot(N, u.hr.xyz), dot(N, u.hu.xyz), dot(N, u.hf.xyz));
  let rng = max(tn.h0.z, 1.0);
  let w = max(tn.h0.w, 0.01);
  let vb = max(tn.h3.w, 0.005);
  var acc = 0.0;
  var bt = vec3f(0.0);
  for (var k = 0; k < n; k++) {
    let L = tn.bl[3 * k]; let F = tn.bl[3 * k + 1]; let U = tn.bl[3 * k + 2].xyz;
    let d = Pl - L.xyz;
    let f = dot(d, F.xyz);
    if (f < 0.5) { continue; }
    let d2 = dot(d, d);
    if (d2 > 16.0 * rng * rng) { continue; }
    // the height over the lamp and the side offset, per metre ahead
    let v = dot(d, U) / f;
    let h2 = max(d2 / (f * f) - 1.0 - v * v, 0.0);
    if (h2 > 9.0 * w * w || v >= tn.h1.x + tn.h1.z) { continue; }      // above the cutoff: the mask is 0
    let mask = smoothstep(tn.h1.x + tn.h1.z, tn.h1.x - tn.h1.z, v);
    let dv = tn.h1.x - v;
    let vert = mix(0.12, 1.0, exp(-dv * dv / (2.0 * vb * vb)));
    let att = 1.0 / (1.0 + d2 / (rng * rng));
    let ndl = clamp((dot(Nl, -d * inverseSqrt(max(d2, 1e-4))) + tn.h2.x) / (1.0 + tn.h2.x), 0.0, 1.0);
    let a = L.w * F.w * exp(-h2 / (2.0 * w * w)) * vert * mask * att * ndl;
    acc += a;
    bt += lampTint(tn.bl[3 * k + 2].w) * a;
  }
  g_bt = select(tuneCol(), bt / max(acc, 1e-6), acc > 1e-6);
  // the player's own cabin from the cockpit camera: what comes in through the rear window
  if (u.camF.w > 0.5 && dot(P, P) < 9.0) { acc *= 0.25; }
  // a soft ceiling on the sum: one car as it is, a pack behind (its cars shade each other, no shadows here) no brighter than ~1.5
  acc = acc / sqrt(1.0 + acc * acc / 0.49);
  return acc * tn.h0.x * tn.nl.y;
}
// LAMP3: the same lamps on the cars' paint and glass, the player's own car too (a car behind lights its tail). x: the light (the
// beam's shape, a third of it above the cutoff: a low beam's stray light, or a tail would be lit to the bumper only), y: the shine,
// a GGX spot per lamp (the two 1.2 m apart; rough, ks its strength). No shadows. A car's own lamps are ahead of its body: skipped.
fn botCar(P: vec3f, N: vec3f, V: vec3f, ks: f32, rough: f32) -> vec2f {
  let n = min(i32(tn.nl.x), 6);
  if (n == 0) { return vec2f(0.0); }
  let dP = P - u.hp.xyz;
  let Pl = vec3f(dot(dP, u.hr.xyz), dot(dP, u.hu.xyz), dot(dP, u.hf.xyz));
  let Nl = vec3f(dot(N, u.hr.xyz), dot(N, u.hu.xyz), dot(N, u.hf.xyz));
  let Vl = vec3f(dot(V, u.hr.xyz), dot(V, u.hu.xyz), dot(V, u.hf.xyz));
  let rng = max(tn.h0.z, 1.0);
  let w = max(tn.h0.w, 0.01);
  let vb = max(tn.h3.w, 0.005);
  let nv = max(dot(Nl, Vl), 0.001);
  var e = 0.0;
  var sp = 0.0;
  var bt = vec3f(0.0);
  for (var k = 0; k < n; k++) {
    let e0 = e + sp;
    let L = tn.bl[3 * k]; let F = tn.bl[3 * k + 1]; let U = tn.bl[3 * k + 2].xyz;
    let d = Pl - L.xyz;
    let f = dot(d, F.xyz);
    let d2 = dot(d, d);
    if (f < 0.3 || d2 > 3600.0) { continue; }
    let v = dot(d, U) / f;
    let h2 = max(d2 / (f * f) - 1.0 - v * v, 0.0);
    if (h2 > 9.0 * w * w) { continue; }
    let mask = mix(0.35, 1.0, smoothstep(tn.h1.x + tn.h1.z, tn.h1.x - tn.h1.z, v));
    let dv = tn.h1.x - v;
    let vert = mix(0.12, 1.0, exp(-dv * dv / (2.0 * vb * vb)));
    let lamp = F.w * exp(-h2 / (2.0 * w * w)) * vert * mask / (1.0 + d2 / (rng * rng));
    e += L.w * lamp * clamp((dot(Nl, -d * inverseSqrt(max(d2, 1e-4))) + 0.15) / 1.15, 0.0, 1.0);
    let both = L.w > 1.5;
    let R = cross(U, F.xyz) * select(0.0, 0.6, both);
    for (var j = 0; j < select(1, 2, both); j++) {
      let l = normalize(L.xyz + R * (1.0 - 2.0 * f32(j)) - Pl);
      let nl = dot(Nl, l);
      if (nl <= 0.0) { continue; }
      let H = normalize(Vl + l);
      sp += lamp * ks * D_GGX(max(dot(Nl, H), 0.0), rough) * fresnel(vec3f(0.04), max(dot(Vl, H), 0.0)).x / (4.0 * nv * nl + 0.001) * nl;
    }
    bt += lampTint(tn.bl[3 * k + 2].w) * (e + sp - e0);
  }
  g_bt = select(tuneCol(), bt / max(e + sp, 1e-6), e + sp > 1e-6);
  e = e / sqrt(1.0 + e * e / 1.44);   // the soft ceiling, as on the track
  return vec2f(e, sp) * tn.h0.x * tn.nl.y;
}
@fragment fn fs(i: VO) -> @location(0) vec4f { return shade_(i, CUT_A2C); }
// WHEEL1: the rim (the car's tpage4, its quarter u, v < 0.5, centre 0.25, 0.25) smeared round its centre by the wheels' turn in a
// frame (radians, per corner: rect = (spin, 0, 0, 8), runtime/web/r_web.c wheel_corners): 12 samples over the arc. The tyre's tread
// and the rest of the page as is. tn.w0.x: the live blur scale (gpu/tune.ts).
@fragment fn fs_wheel(i: VO) -> @location(0) vec4f {
  let uv = i.uvq.xy / i.uvq.z;
  let gx = dpdx(uv); let gy = dpdy(uv);
  let d = uv - vec2f(0.25);
  let ang = min(select(0.0, i.rect.x, i.rect.w == 8.0) * tn.w0.x, 2.6);
  var t: vec4f;
  if (ang > 0.02 && all(uv >= vec2f(0.0)) && all(uv <= vec2f(0.5)) && dot(d, d) < 0.0625) {
    var acc = vec4f(0.0);
    for (var k = 0; k < 12; k++) {
      let a = ang * (f32(k) / 11.0 - 0.5);
      let cs = cos(a); let sn = sin(a);
      let p = vec2f(0.25) + vec2f(d.x * cs - d.y * sn, d.x * sn + d.y * cs);
      acc += textureSampleGrad(tx, sm, clamp(p, vec2f(0.002), vec2f(0.498)), gx, gy);
    }
    t = acc / 12.0;
  } else {
    t = textureSampleGrad(tx, sm, uv, gx, gy);
  }
  var r = t * i.color;
  r = vec4f(r.rgb * dayl(), r.a);
  if (dot(u.hf.xyz, u.hf.xyz) > 0.5) { r = vec4f(r.rgb + t.rgb * headlight(i) * tn.h4.x, r.a); }
  // ?t_wheeldbg=1: the corner's turn as red (none: green), to see which rims the runtime matched
  if (tn.w0.w > 0.0 && i.rect.w == 8.0) { r = vec4f(mix(vec3f(0.0, 0.6, 0.0), vec3f(1.0, 0.0, 0.0), clamp(i.rect.x * 2.0, 0.0, 1.0)), r.a); }
  if (u.alphaRef > 0.0 && r.a < u.alphaRef) { discard; }
  if (u.hard > 0.5) { r.a = 1.0; }
  return vec4f(fog(r.rgb, i.uvq.z), r.a);
}
// ---- car paint (PC dx11_shaders.h PSMaterial car branch, shaders/material_core.inc mat_shade_car; [car_paint] values of dx11z.ini) ----
const PI = 3.14159265;
const P_METAL = 0.2; const P_GRAZING = 0.5; const P_FLAKE_SCALE = 1200.0; const P_FLAKE = 0.015; const P_SILVER = 0.5;
const P_COAT = 1.0; const P_COAT_GLOSS = 0.0; const P_PEEL = 0.5; const P_PEEL_SCALE = 48.0; const P_ROUGH = 0.15; const P_METAL_MAP = 0.0;
const P_SPEC = 20.0; const P_REFL = 1.0; const P_GLOW = 35.8; const P_GLOW_ANG = 15.0; const P_GLOW_SAT = 0.6;
const P_VIEW_LIGHT = 1.2; const P_VIEW_DARK = 0.25; const P_ENV_DIFFUSE = 0.3; const P_ENV_GLOW = 0.0;
const P_DMG_DARK = 0.55;
const P_CAR_BIAS = 0.0; const P_SEAM = 0.85;
const P_SUN_FOG = 150.0; const P_LIGHT_GAIN = 1.7; const P_DARK_MATTE = 1.0; const P_DARK_POWER = 4.0; const P_SUN_REFL = 0.1;
const MAXMIP = 8.0;
const SUN_COL = vec3f(1.0, 0.95, 0.85);
fn lum(c: vec3f) -> f32 { return dot(c, vec3f(0.2126, 0.7152, 0.0722)); }
fn D_GGX(nh: f32, r: f32) -> f32 { let a = r * r; let a2 = a * a; let d = nh * nh * (a2 - 1.0) + 1.0; return a2 / (PI * d * d + 1e-7); }
fn G1(nx: f32, k: f32) -> f32 { return nx / (nx * (1.0 - k) + k + 1e-7); }
fn G_Smith(nv: f32, nl: f32, r: f32) -> f32 { let k = (r + 1.0) * (r + 1.0) / 8.0; return G1(nv, k) * G1(nl, k); }
fn fresnel(F0: vec3f, c: f32) -> vec3f { let t = 1.0 - c; let t2 = t * t; return F0 + (vec3f(1.0) - F0) * (t2 * t2 * t); }
fn fresnel_rk(F0: vec3f, c: f32, r: f32, k: f32) -> vec3f { let t = 1.0 - c; let t2 = t * t; let g = 1.0 - r; let Fm = max(vec3f(g), F0); return F0 + (Fm - F0) * (t2 * t2 * t) * k; }
fn hash2(x: i32, y: i32) -> f32 { var h = u32(x) * 374761393u + u32(y) * 668265263u; h = (h ^ (h >> 13u)) * 1274126177u; h = h ^ (h >> 16u); return f32(h & 16777215u) / 16777215.0; }
fn flake_offset(uv: vec2f, s: f32) -> vec2f { let c = floor(uv * s); let x = i32(c.x); let y = i32(c.y); return vec2f(hash2(x, y), hash2(x + 7919, y + 104729)) * 2.0 - vec2f(1.0); }
// smooth value noise in [-1, 1]^2 (PC material_core.inc mat_peel_offset): the clear coat's orange-peel ripple
fn peel_offset(uv: vec2f, s: f32) -> vec2f {
  let p = uv * s; let c = floor(p); var f = fract(p); f = f * f * (vec2f(3.0) - 2.0 * f);
  let x = i32(c.x); let y = i32(c.y);
  let a = vec2f(hash2(x, y), hash2(x + 7919, y + 104729)); let b = vec2f(hash2(x + 1, y), hash2(x + 7920, y + 104729));
  let c0 = vec2f(hash2(x, y + 1), hash2(x + 7919, y + 104730)); let d = vec2f(hash2(x + 1, y + 1), hash2(x + 7920, y + 104730));
  return mix(mix(a, b, f.x), mix(c0, d, f.x), f.y) * 2.0 - vec2f(1.0);
}
fn tilt(T: mat3x3f, off: vec2f, s: f32) -> vec3f { return normalize(T * normalize(vec3f(off * s, 1.0))); }
fn cotangent(N: vec3f, p1: vec3f, p2: vec3f, uv1: vec2f, uv2: vec2f) -> mat3x3f {
  let a = cross(p2, N); let b = cross(N, p1);
  let T = a * uv1.x + b * uv2.x; let B = a * uv1.y + b * uv2.y;
  let im = inverseSqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
  return mat3x3f(T * im, B * im, N);
}
fn toWorld(d: vec3f) -> vec3f { return d.x * u.camR.xyz + d.y * u.camU.xyz - d.z * u.camF.xyz; }
fn cube(d: vec3f, mip: f32) -> vec4f { return textureSampleLevel(cubeTx, cubeSm, toWorld(d), mip); }
fn envGain(c: vec3f, g: f32) -> vec3f { return min(c, vec3f(1.0)) + max(c - vec3f(1.0), vec3f(0.0)) * g; }
fn envK(Nr: vec3f, V: vec3f, mip: f32, keep: f32) -> vec3f {
  if (u.camR.w < 0.5) { return vec3f(0.0); }
  let e = cube(reflect(-V, Nr), mip); let pk = max(e.r, max(e.g, e.b));
  let sh = select(0.0, clamp(e.a / pk, 0.0, 1.0), pk > 1e-5);
  return min(e.rgb * (1.0 - (1.0 - keep) * sh), vec3f(64.0));
}
fn envCone(d: vec3f, cone: f32, g: f32) -> vec3f {
  if (u.camR.w < 0.5) { return vec3f(0.0); }
  let mip = clamp(log2(max(exp2(MAXMIP) * cone / 90.0, 1.0)), 0.0, MAXMIP);
  let e = cube(d, mip); let pk = max(e.r, max(e.g, e.b));
  let sh = select(0.0, clamp(e.a / pk, 0.0, 1.0), pk > 1e-5);
  return envGain(min(e.rgb * (1.0 - sh), vec3f(64.0)), g);
}
fn sunVisibility() -> f32 {
  if (u.camU.w < 0.5) { return 1.0; }
  let e = cube(u.sun.xyz, MAXMIP - 5.0); let pk = max(e.r, max(e.g, e.b));
  var vis = clamp(e.a / 0.5, 0.0, 1.0) * clamp(pk - 0.5, 0.0, 1.0);
  if (u.fogColor.w > 0.0) { vis *= 1.0 - clamp((1.0 - exp(-u.fogDensity * P_SUN_FOG)) * u.fogScale, 0.0, 1.0); }
  return vis;
}
fn shade_car(Nb: vec3f, Nc: vec3f, N: vec3f, V: vec3f, L: vec3f, base: vec3f, df: vec3f, sun: vec3f, env_base: vec3f, env_coat: vec3f,
             metallic: f32, roughness: f32, spec_s: f32, refl_s: f32, coat: f32, coat_r: f32, sun_glow: f32, view_light: f32,
             env_irr: vec3f, env_glow_col: vec3f, env_diffuse: f32, env_glow: f32, light_gain: f32, area: vec3f) -> vec3f {
  let lit = lum(df);
  let F0 = mix(vec3f(0.04), mix(base, vec3f(0.85), P_SILVER), metallic);
  let H = normalize(V + L); let VdotH = max(dot(V, H), 0.0);
  let NdotV = max(dot(Nb, V), 0.001); let NdotL = max(dot(Nb, L), 0.0); let NdotH = max(dot(Nb, H), 0.0);
  let spec = sun * spec_s * lit * (D_GGX(NdotH, roughness) * G_Smith(NdotV, NdotL, roughness) * fresnel(F0, VdotH)) / (4.0 * NdotV * NdotL + 0.001) * NdotL;
  let Fr = fresnel_rk(F0, NdotV, roughness, P_GRAZING);
  let env_w = clamp(2.0 * (1.0 - roughness), 0.0, 1.0);
  let refl = env_base * Fr * refl_s * env_w;
  let sNdotL = max(dot(N, L), 0.0); let sNdotV = max(dot(N, V), 0.0);
  let ang = clamp(P_GLOW_ANG, 5.0, 85.0);
  let gk = log(0.5) / log(cos(ang * 0.017453292));
  let lobe = sun_glow * pow(sNdotL, gk) * lit;
  let sun_lum = lum(sun);
  let glow_env = env_glow_col * env_glow; let glow_env_lum = lum(glow_env);
  let base_lum = lum(base);
  // the paint's colourfulness from the page around the texel (a far mip), not the texel's own: a grey damage scrape in blue paint
  // took the white-paint lift (the whole sun glow as brightness, the achromatic gain) and lit up like a glint
  let amax = max(area.r, max(area.g, area.b));
  let chroma = clamp((amax - min(area.r, min(area.g, area.b))) / max(amax, 1e-4), 0.0, 1.0);
  let sat = P_GLOW_SAT * chroma;
  let base_pp = max(vec3f(base_lum) + (base - vec3f(base_lum)) * (1.0 + lobe * sat * sun_lum + glow_env_lum * sat), vec3f(0.0));
  let wgt = (1.0 - metallic) * (vec3f(1.0) - Fr * env_w);
  let d0 = base_pp * df * wgt;
  let achroma = (1.0 - chroma) * (1.0 - chroma);
  let add = base_pp * sun * (lobe * (1.0 - sat)) * wgt + base_pp * (glow_env * (1.0 - sat) + env_irr * env_diffuse) * wgt + d0 * (view_light * sNdotV * sNdotV + max(light_gain - 1.0, 0.0) * achroma);
  let room = (vec3f(1.0) - d0) / max(add, vec3f(1e-4));
  let s_max = min(min(room.x, min(room.y, room.z)), 1e4);
  let knee = select(0.0, s_max * (1.0 - exp(-1.0 / s_max)), s_max > 0.0);
  let diffuse = (d0 + add * knee) * (1.0 - P_VIEW_DARK * (1.0 - sNdotV) * (1.0 - sNdotV));
  let under = diffuse + spec + refl;
  let cNdotV = max(dot(Nc, V), 0.001); let cNdotL = max(dot(Nc, L), 0.0); let cNdotH = max(dot(Nc, H), 0.0);
  let Fc = fresnel_rk(vec3f(0.04), cNdotV, coat_r, P_GRAZING) * coat;
  let Fcs = fresnel(vec3f(0.04), VdotH) * coat;
  let spec_coat = sun * spec_s * lit * (D_GGX(cNdotH, coat_r) * G_Smith(cNdotV, cNdotL, coat_r) * Fcs) / (4.0 * cNdotV * cNdotL + 0.001) * cNdotL;
  let refl_coat = env_coat * Fc * refl_s;
  return under * (vec3f(1.0) - Fc) + spec_coat + refl_coat;
}
@fragment fn fs_car(i: VO) -> @location(0) vec4f {
  let uv = i.uvq.xy / i.uvq.z;
  let albedo = textureSampleBias(tx, sm, uv, u.lodBias + P_CAR_BIAS);
  let pk = textureSample(paintTx, sm, uv).rg;
  let d = 1.0 / max(i.uvq.z, 1e-6);
  let P = i.ray * d;
  let p1 = dpdx(P); let p2 = dpdy(P);
  let uv1 = dpdx(uv); let uv2 = dpdy(uv);
  let fw = length(fwidth(uv));
  let a = albedo.a * i.color.a;
  if (u.alphaRef > 0.0 && a < u.alphaRef) { discard; }
  // runtime/pu_paint.c: G 0.5 neutral; above, paint darker than its band (seams: matte by the dark power); below, damage strength
  let gv = pk.g * 255.0 - 127.5;
  var keep = pow(1.0 - clamp(gv / 127.5, 0.0, 1.0), P_DARK_POWER);
  keep = clamp(1.0 - P_DARK_MATTE * (1.0 - keep), 0.0, 1.0);
  // damage: darker by its strength, and the gloss goes as much
  let dmg = clamp(-gv / 127.5, 0.0, 1.0);
  keep = keep * (1.0 - dmg);
  let base = albedo.rgb * (1.0 - P_DMG_DARK * dmg);
  let V = -normalize(P);
  var Ngeo = normalize(cross(p1, p2));
  if (dot(Ngeo, P) > 0.0) { Ngeo = -Ngeo; }
  if (i.nrm.w > 0.5) {
    var ns = i.nrm.xyz; let l2 = dot(ns, ns);
    if (l2 > 1e-24) {
      ns = ns * inverseSqrt(l2);
      if (dot(ns, Ngeo) < 0.0) { ns = -ns; }
      let nv = dot(ns, V);
      if (nv < 0.05) { ns = normalize(ns + V * (0.05 - nv)); }
      Ngeo = ns;
    }
  }
  let N = Ngeo;
  let chrome = P_METAL_MAP * keep;
  let metal_c = clamp(P_METAL * keep + chrome, 0.0, 1.0);
  let coat_c = clamp(P_COAT * (1.0 - chrome), 0.0, 1.0) * keep;
  let rough = mix(1.0, P_ROUGH, keep);
  let cg = 1.0 - P_COAT_GLOSS; let rough_coat = max(cg * cg, 0.02);
  let T = cotangent(N, p1, p2, uv1, uv2);
  let fade = clamp(2.0 - fw * P_FLAKE_SCALE, 0.0, 1.0);
  var Nb = N;
  if (P_FLAKE * keep * fade > 0.0) { Nb = tilt(T, flake_offset(uv, P_FLAKE_SCALE), P_FLAKE * keep * fade * 0.6); }
  // the coat's ripple, faded out where its cells get smaller than two pixels (the PC has no fade: a far car shimmered)
  let peel_fade = clamp(2.0 - fw * P_PEEL_SCALE * 4.0, 0.0, 1.0);
  var Nc = N;
  if (P_PEEL * peel_fade > 0.0) { Nc = tilt(T, peel_offset(uv, P_PEEL_SCALE), P_PEEL * peel_fade * 0.08); }
  let vis = sunVisibility();
  let sun = SUN_COL * P_SUN_REFL * vis;
  let env_b = envGain(envK(Nb, V, rough * MAXMIP, P_SUN_REFL * vis), u.x0.x);
  let env_c = envGain(envK(Nc, V, rough_coat * MAXMIP, P_SUN_REFL * vis), u.x0.x);
  let env_irr = envCone(N, 60.0, u.x0.x);
  let env_glow = envCone(N, P_GLOW_ANG, u.x0.x);
  // the light (sun lobe, view light, sky fill, gain) falls on every paint texel: it scales the texel's own colour, so seams stay
  // dark. Only the shine (sun spot, reflection, coat) follows the texel's darkness. Scaled by it too, a damage scrape (darker
  // paint texels) lost the light and showed as a grey hole in lit paint.
  var rgb = shade_car(Nb, Nc, N, V, u.sun.xyz, base, i.color.rgb, sun, env_b, env_c, metal_c, rough, P_SPEC * keep, P_REFL * keep,
                      coat_c, rough_coat, P_GLOW, P_VIEW_LIGHT, env_irr, env_glow, P_ENV_DIFFUSE, P_ENV_GLOW,
                      P_LIGHT_GAIN, textureSampleLevel(tx, sm, uv, 3.0).rgb);
  // the seams (paint darker than its band, G above 128) darker once more by that ratio: the light lifts (gain, view light, sky) and
  // the knee washed them out on light paint (the user picked 0.85, 2026-11-26; ?seam=0 = off, ?seam=<0..3> to try)
  if (P_SEAM > 0.0) { rgb *= max(mix(1.0, clamp(1.0 - gv / 127.5, 0.0, 1.0), P_SEAM), 0.0); }
  rgb = mix(albedo.rgb * i.color.rgb, rgb, pk.r);   // texels the game does not paint keep the stock look
  rgb *= dayl();
  // HEAD2: the player's beams on the car: its colour lit (tn.h4.x), the lamps' spot in the clear coat by the paint's gloss (tn.h4.y)
  if (dot(u.hf.xyz, u.hf.xyz) > 0.5) {
    let hl = headAt(P, N, V, tn.h4.y * (0.25 + 0.75 * keep * pk.r) * 20.0, mix(0.35, 0.08, keep * pk.r));
    rgb += albedo.rgb * hl.rgb * tn.h4.x + headCol() * hl.w;
    let bc = botCar(P, N, V, tn.h4.y * (0.25 + 0.75 * keep * pk.r) * 20.0, mix(0.35, 0.14, keep * pk.r));
    rgb += g_bt * (albedo.rgb * bc.x * tn.h4.x + bc.y);
  }
  return vec4f(fog(rgb, i.uvq.z), a);
}
// ---- intact car glass (GLASS1; PC car editor's Glass material: roughness 0.02, specular 20, reflection 1, grazing 1, no env
// diffuse): the R1 cube's reflection by a strong Fresnel, the sun's spot as on the paint. A second pass over the glass page's draw,
// after the view's opaque part (runtime/web/r_web.c glass_defer), premultiplied: what is under it (the game's own glass, its tint
// and alpha, and what is seen through) keeps (1 - F), the reflection adds. paintTx.g = 1: intact see-through glass
// (runtime/pu_paint.c glass_map); elsewhere (seals, frame, broken glass) nothing is drawn.
const G_ROUGH = 0.02; const G_SPEC = 20.0; const G_REFL = 1.0; const G_F0 = 0.04;
@fragment fn fs_glass(i: VO) -> @location(0) vec4f {
  let uv = i.uvq.xy / i.uvq.z;
  let g = textureSample(paintTx, sm, uv).g * select(0.0, 1.0, u.camR.w > 0.5);
  let d = 1.0 / max(i.uvq.z, 1e-6);
  let P = i.ray * d;
  var N = normalize(cross(dpdx(P), dpdy(P)));
  if (dot(N, P) > 0.0) { N = -N; }
  let V = -normalize(P);
  if (i.nrm.w > 0.5) {
    var ns = i.nrm.xyz; let l2 = dot(ns, ns);
    if (l2 > 1e-24) {
      ns = ns * inverseSqrt(l2);
      if (dot(ns, N) < 0.0) { ns = -ns; }
      let nv = dot(ns, V);
      if (nv < 0.05) { ns = normalize(ns + V * (0.05 - nv)); }
      N = ns;
    }
  }
  if (g < 0.5) { discard; }
  // camF.w: the cockpit camera (r_web.c paint_uniform): the player's own glass, seen from inside (within 3 m), reflects nothing
  if (u.camF.w > 0.5 && dot(P, P) < 9.0) { discard; }
  let L = u.sun.xyz; let H = normalize(V + L);
  let NdotV = max(dot(N, V), 0.001); let NdotL = max(dot(N, L), 0.0); let NdotH = max(dot(N, H), 0.0); let VdotH = max(dot(V, H), 0.0);
  let t = 1.0 - NdotV; let t2 = t * t;
  let F = G_F0 + (1.0 - G_F0) * t2 * t2 * t;
  let vis = sunVisibility();
  let sun = SUN_COL * P_SUN_REFL * vis;
  let env = envGain(envK(N, V, G_ROUGH * MAXMIP, P_SUN_REFL * vis), u.x0.x);
  let spec = sun * G_SPEC * lum(i.color.rgb) * (D_GGX(NdotH, G_ROUGH) * G_Smith(NdotV, NdotL, G_ROUGH) * fresnel(vec3f(G_F0), VdotH)) / (4.0 * NdotV * NdotL + 0.001) * NdotL;
  var refl = (env * F * G_REFL + spec) * dayl();
  if (dot(u.hf.xyz, u.hf.xyz) > 0.5) { let gb = botCar(P, N, V, tn.h4.y * 20.0, 0.05).y; refl += headCol() * headAt(P, N, V, tn.h4.y * 20.0, 0.05).w + g_bt * gb; }
  // the fog hides the reflection as it hides the glass under it (that one is fogged already)
  let clear = fog(vec3f(1.0), i.uvq.z).r - fog(vec3f(0.0), i.uvq.z).r;   // 1 - the fog's share
  let out_ = vec4f(refl * clear, F * clear);
  return out_;
}
// the game's reflection pass over a car page: off the paint, which has its own
@fragment fn fs_mask(i: VO) -> @location(0) vec4f {
  let pk = textureSample(paintTx, sm2, i.aux.xy / max(i.aux.z, 1e-6)).rg;
  var r = shade(i);
  // the intact glass (g) has the cube's reflection too: off it when the cube is there
  return vec4f(r.rgb, r.a * (1.0 - max(pk.r, select(select(0.0, 0.75, abs(pk.g - 100.0 / 255.0) < 0.03), 1.0, pk.g > 0.9) * select(0.0, 1.0, u.camR.w > 0.5))));
}
// a cube face (PC dx11_shaders.h EmissiveGain, SunMaskOutput): em = gain, threshold, power (below 0: full-bright vertices only), sun sprite
@fragment fn fs_cap(i: VO) -> @location(0) vec4f {
  var r = shade(i);
  if (u.em.x > 1.0) {
    let peak = max(r.r, max(r.g, r.b));
    var x = clamp((peak - u.em.y) / max(1.0 - u.em.y, 1e-4), 0.0, 1.0);
    if (u.em.z < 0.0) { x *= clamp((min(i.color.r, min(i.color.g, i.color.b)) - 0.9) / 0.08, 0.0, 1.0); }
    r = vec4f(r.rgb * (1.0 + (u.em.x - 1.0) * pow(x, max(abs(u.em.z), 0.01))), r.a);
  }
  if (u.em.w > 0.5) { let a = r.rgb * r.a; return vec4f(a, max(a.r, max(a.g, a.b))); }
  return r;
}`;
const BLIT = /* wgsl */`
@group(0) @binding(0) var tx: texture_2d<f32>;
@group(0) @binding(1) var sm: sampler;
struct VO { @builtin(position) pos: vec4f, @location(0) uv: vec2f };
@vertex fn vs(@builtin(vertex_index) i: u32) -> VO {
  var o: VO; let x = f32(i & 1u) * 2.0; let y = f32((i >> 1u) & 1u) * 2.0;
  o.pos = vec4f(x * 2.0 - 1.0, 1.0 - y * 2.0, 0.0, 1.0); o.uv = vec2f(x, y); return o;
}
@fragment fn fs(i: VO) -> @location(0) vec4f { return textureSampleLevel(tx, sm, i.uv, 0.0); }`;

// LAMP1: light bloom. Every draw also writes a second target whose blend keeps only the additive draws (lamp and street
// light glows, head/brake lights, flares: the game's own light sprites), opaque draws clear it (no halo through a wall),
// alpha-blended ones dim it. At a present that target goes to a quarter-size chain: downsample, 9-tap blur both ways,
// a wide horizontal streak (lens), then the composite adds both to the frame. ?bloom=0 off (off too with gfx low and with
// the "New headlights" mod off: no glow target, no passes), ?bloom=<k>.
const BLOOM_WGSL = /* wgsl */`
@group(0) @binding(0) var tx: texture_2d<f32>;
@group(0) @binding(1) var sm: sampler;
@group(0) @binding(2) var tb: texture_2d<f32>;
@group(0) @binding(3) var ts: texture_2d<f32>;
// live tuning (gpu/tune.ts): k.x overall, k.y halo, k.z streak, k.w wide halo; s.x streak threshold, s.y streak length
struct BT { k: vec4f, s: vec4f };
@group(0) @binding(4) var<uniform> bt: BT;
struct VO { @builtin(position) pos: vec4f, @location(0) uv: vec2f };
@vertex fn vs(@builtin(vertex_index) i: u32) -> VO {
  var o: VO; let x = f32(i & 1u) * 2.0; let y = f32((i >> 1u) & 1u) * 2.0;
  o.pos = vec4f(x * 2.0 - 1.0, 1.0 - y * 2.0, 0.0, 1.0); o.uv = vec2f(x, y); return o;
}
fn px(t: texture_2d<f32>) -> vec2f { return 1.0 / vec2f(textureDimensions(t)); }
// full-size glow -> quarter: 4 bilinear taps = a 4x4 box
@fragment fn fs_down(i: VO) -> @location(0) vec4f {
  let d = px(tx);
  let t0 = textureSampleLevel(tx, sm, i.uv + d * vec2f(-1.0, -1.0), 0.0).rgb; let t1 = textureSampleLevel(tx, sm, i.uv + d * vec2f(1.0, -1.0), 0.0).rgb;
  let t2 = textureSampleLevel(tx, sm, i.uv + d * vec2f(-1.0, 1.0), 0.0).rgb; let t3 = textureSampleLevel(tx, sm, i.uv + d * vec2f(1.0, 1.0), 0.0).rgb;
  // half mean, half max: a lamp a few pixels wide keeps its strength in the quarter image
  let c = 0.5 * (t0 + t1 + t2 + t3) * 0.25 + 0.5 * max(max(t0, t1), max(t2, t3));
  return vec4f(c, 1.0);
}
fn blur(uv: vec2f, dir: vec2f, step: f32) -> vec4f {
  let w = array<f32, 5>(0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
  var c = textureSampleLevel(tx, sm, uv, 0.0).rgb * w[0];
  for (var k = 1; k < 5; k++) {
    let o = dir * f32(k) * step;
    c += (textureSampleLevel(tx, sm, uv + o, 0.0).rgb + textureSampleLevel(tx, sm, uv - o, 0.0).rgb) * w[k];
  }
  return vec4f(c, 1.0);
}
@fragment fn fs_bh(i: VO) -> @location(0) vec4f { return blur(i.uv, vec2f(px(tx).x, 0.0), 1.2); }
@fragment fn fs_bv(i: VO) -> @location(0) vec4f { return blur(i.uv, vec2f(0.0, px(tx).y), 1.2); }
// the wide pass adds a soft halo to the tight core (keeps the core: c + wide)
@fragment fn fs_bh2(i: VO) -> @location(0) vec4f { return blur(i.uv, vec2f(px(tx).x, 0.0), 3.5); }
@fragment fn fs_bv2(i: VO) -> @location(0) vec4f { return blur(i.uv, vec2f(0.0, px(tx).y), 3.5) * bt.k.w; }
// the lens streak: a long thin horizontal smear of the brightest glow
@fragment fn fs_streak(i: VO) -> @location(0) vec4f {
  let d = px(tx).x;
  var c = vec3f(0.0); var wsum = 0.0;
  for (var k = -16; k <= 16; k++) {
    let w = exp(-abs(f32(k)) / 6.0);
    let t = textureSampleLevel(tx, sm, i.uv + vec2f(f32(k) * bt.s.y * d, 0.0), 0.0).rgb;
    c += max(t - vec3f(bt.s.x), vec3f(0.0)) * w; wsum += w;
  }
  return vec4f(c / wsum * 3.0 * vec3f(0.75, 0.85, 1.0), 1.0);
}
@fragment fn fs_comp(i: VO) -> @location(0) vec4f {
  let c = textureSampleLevel(tx, sm, i.uv, 0.0).rgb;
  let b = (textureSampleLevel(tb, sm, i.uv, 0.0).rgb * bt.k.y + textureSampleLevel(ts, sm, i.uv, 0.0).rgb * bt.k.z) * bt.k.x;
  // screen-style add: bright light never clips to a flat white patch
  return vec4f(c + b * (vec3f(1.0) - c * 0.5), 1.0);
}`;

// GLASS1: the glass pass is premultiplied (its colour is the reflection, its alpha the share of what is under it that goes)
const GLASS_BLEND: GPUBlendState = { color: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' }, alpha: { srcFactor: 'zero', dstFactor: 'one' } };
// LANE1: the alpha went into the coverage; the target's own alpha stays
const A2C_BLEND: GPUBlendState = { color: { srcFactor: 'one', dstFactor: 'zero' }, alpha: { srcFactor: 'zero', dstFactor: 'one' } };
const BLEND: (GPUBlendState | undefined)[] = [
  { color: { srcFactor: 'src-alpha', dstFactor: 'one-minus-src-alpha' }, alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' } },
  { color: { srcFactor: 'src-alpha', dstFactor: 'one' }, alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' } },
  { color: { srcFactor: 'zero', dstFactor: 'one-minus-src-alpha' }, alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' } },
  { color: { srcFactor: 'dst', dstFactor: 'zero' }, alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' } },
  undefined,
];
const DEPTH: GPUCompareFunction[] = ['never', 'less', 'equal', 'less-equal', 'greater', 'not-equal', 'greater-equal', 'always'];
const ADDR: GPUAddressMode[] = ['clamp-to-edge', 'repeat', 'mirror-repeat'];
const CULL: GPUCullMode[] = ['none', 'back', 'front'];
const TOPO: GPUPrimitiveTopology[] = ['triangle-list', 'line-list', 'point-list'];

// The race's mode for this window: its real pixels (720 to 2160 lines), its shape from 4:3 to 32:9. ?ws=0 keeps 4:3, ?rh=<lines> caps the lines.
export function raceMode(): [number, number] {
  const q = new URLSearchParams(location.search);
  const dpr = devicePixelRatio || 1, pw = Math.max(1, innerWidth * dpr), ph = Math.max(1, innerHeight * dpr);
  const aspect = q.get('ws') === '0' ? 4 / 3 : Math.min(32 / 9, Math.max(4 / 3, pw / ph));
  const cap = Math.min(gfxLines(), Number(q.get('rh') ?? 2160) || 2160);
  const h = Math.max(Math.min(720, cap), Math.min(cap, Math.round(Math.min(ph, pw / aspect)))) & ~1;
  return [Math.round(h * aspect / 8) * 8, h];
}

// The pixels the game's screen (lw x lh) is drawn at: the largest of its shape inside the window's real pixels, at most 2160 lines
// (?rh=<lines> caps them). A window of another size changes only these; its shape changes the game's screen too (r_web.c r_reshape).
// scale: FPS1, a race the GPU cannot draw in time (perf.ts); under 540 lines only when the window is.
function fitTarget(lw: number, lh: number, scale: number): [number, number] {
  const q = new URLSearchParams(location.search);
  const dpr = devicePixelRatio || 1, pw = Math.max(1, innerWidth * dpr), ph = Math.max(1, innerHeight * dpr);
  const aspect = lw / lh, cap = Math.min(gfxLines(), Number(q.get('rh') ?? 2160) || 2160);
  const full = Math.max(480, Math.min(cap, Math.round(Math.min(ph, pw / aspect))));
  const h = Math.max(Math.min(540, full), Math.round(full * scale)) & ~1;
  return [Math.max(2, Math.round(h * aspect / 2) * 2), h];
}

export interface RendererStats { jsSum: number; jsMax: number; gapMax: number; slow: number; submitMax: number; frames: number; segments: number; draws: number; lastDraws: number; lastVerts: number; textures: number; timer: GpuTimer | null; gaps: Uint32Array; jsAll: number; setScale(s: number): void; game: GameSide; adapter: string; rafs: number; blocked: number; doneSum: number; W: number; H: number; shots: Map<number, ArrayBuffer>; shotNext: boolean; /** TOD2: the next frame, once */ grab: ((px: ArrayBuffer, w: number, h: number) => void) | null; shotVideo: boolean; onDeviceLost: ((msg: string) => void) | null; /** for the error reports */ where(): { stage: string; track: string; up: string }; }

export async function attachRenderer(memory: WebAssembly.Memory, ptr: number, canvas: HTMLCanvasElement, log: (s: string) => void, wantShots: number[] = [], gpuLoad = 0, glare = true) {
  if (!navigator.gpu) throw new Error('this browser has no WebGPU');
  const adapter = await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' });
  if (!adapter) throw new Error('no WebGPU adapter');
  const device = await adapter.requestDevice({ requiredFeatures: adapter.features.has('timestamp-query') ? ['timestamp-query'] : [], requiredLimits: { maxBufferSize: VERTEX_BUFFER, maxTextureDimension2D: Math.min(8192, adapter.limits.maxTextureDimension2D), maxSamplersPerShaderStage: 16 } });
  const info = (adapter as unknown as { info?: { vendor?: string; architecture?: string; description?: string } }).info;
  log(`[gpu] WebGPU adapter: ${info?.vendor ?? '?'} ${info?.architecture ?? ''} ${info?.description ?? ''}`);
  device.addEventListener('uncapturederror', e => log('[gpu] error: ' + (e as GPUUncapturedErrorEvent).error.message));
  let onDeviceLost: ((msg: string) => void) | null = null;
  device.lost.then(i => { log('[gpu] device lost: ' + i.message); onDeviceLost?.(i.message); });
  const queue = device.queue;
  const timer = device.features.has('timestamp-query') ? new GpuTimer(device) : null;
  const ctx = canvas.getContext('webgpu')!;
  const canvasFormat = navigator.gpu.getPreferredCanvasFormat();
  ctx.configure({ device, format: canvasFormat, alphaMode: 'opaque' });

  let W = canvas.width, H = canvas.height;
  // AA1 (PC dx11z [display] msaa): the scene draws into a 4x multisampled colour + depth pair, resolved into colorTex before a
  // present, a shot or a pixel read. ?msaa=1 turns it off. The PC's alpha-to-coverage ended as "discard below the game's
  // threshold, survivors opaque" (its hard cutout); here the hard cutouts take coverage from alpha since FAR1 (cutKey).
  const msaaParam = Number(new URLSearchParams(location.search).get('msaa') ?? gfxSamples());
  const SAMPLES = msaaParam === 1 ? 1 : 4;
  const bloomParam = new URLSearchParams(location.search).get('bloom');
  const BLOOM = bloomParam === null ? glare && gfxSamples() > 1 : Number(bloomParam) > 0;       // glare: MODS1, off with the new headlights
  loadTune();
  if (new URLSearchParams(location.search).get('tune') === '1') mountTunePanel();
  const makeTargets = () => {
    const colorTex = device.createTexture({ size: [W, H], format: 'rgba8unorm', usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_SRC });
    const msTex = SAMPLES > 1 ? device.createTexture({ size: [W, H], format: 'rgba8unorm', sampleCount: SAMPLES, usage: GPUTextureUsage.RENDER_ATTACHMENT }) : null;
    const depthTex = device.createTexture({ size: [W, H], format: 'depth24plus', sampleCount: SAMPLES, usage: GPUTextureUsage.RENDER_ATTACHMENT });
    const colorView = colorTex.createView();
    return { colorTex, msTex, depthTex, colorView, depthView: depthTex.createView(), drawView: msTex ? msTex.createView() : colorView };
  };
  let { colorTex, msTex, depthTex, colorView, depthView, drawView } = makeTargets();
  // LAMP1 targets: the glow (multisampled like the scene, resolved), the quarter chain, the composite the present shows
  const makeBloom = () => {
    if (!BLOOM) return null;
    const RT = GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING;
    const glowTex = device.createTexture({ size: [W, H], format: 'rgba8unorm', usage: RT });
    const msGlow = SAMPLES > 1 ? device.createTexture({ size: [W, H], format: 'rgba8unorm', sampleCount: SAMPLES, usage: GPUTextureUsage.RENDER_ATTACHMENT }) : null;
    const qw = Math.max(1, Math.ceil(W / 4)), qh = Math.max(1, Math.ceil(H / 4));
    const q = () => device.createTexture({ size: [qw, qh], format: 'rgba16float', usage: RT });
    const a = q(), b = q(), st = q(), w = q();
    const finalTex = device.createTexture({ size: [W, H], format: 'rgba8unorm', usage: RT | GPUTextureUsage.COPY_SRC });
    const glowView = glowTex.createView();
    return { glowTex, msGlow, a, b, st, finalTex, glowView, glowDraw: msGlow ? msGlow.createView() : glowView,
      av: a.createView(), bv: b.createView(), sv: st.createView(), wv: w.createView(), fv: finalTex.createView(),
      all: [glowTex, a, b, st, w, finalTex, ...(msGlow ? [msGlow] : [])] };
  };
  let bloom = makeBloom();
  let glowClear = true;
  if (BLOOM) log(`[gpu] LAMP1 light bloom x${tune.bloom}`);
  log(`[gpu] MSAA x${SAMPLES}`);
  // the multisampled target into colorTex: an empty pass whose end resolves
  const resolve = (enc: GPUCommandEncoder) => {
    if (!msTex) return;
    const att: GPURenderPassColorAttachment[] = [{ view: drawView, resolveTarget: colorView, loadOp: 'load', storeOp: 'store' }];
    if (bloom && bloom.msGlow) att.push({ view: bloom.glowDraw, resolveTarget: bloom.glowView, loadOp: glowClear ? 'clear' : 'load', storeOp: 'store', clearValue: [0, 0, 0, 0] });
    enc.beginRenderPass({ colorAttachments: att, timestampWrites: timer?.pass('scene') }).end();
  };

  // ?paintdbg=1..6: what the paint shader sees (1 paint mask: magenta paint, green stock; 2 normal; 3 environment; 4 vertex light; 5 keep/paint/sun visibility; 6 albedo)
  const paintDbg = Number(new URLSearchParams(location.search).get('paintdbg') ?? 0);
  const PDBG = ['', 'select(vec3f(0.0, 1.0, 0.0), vec3f(1.0, 0.0, 1.0), pk.r > 0.5)', 'N * 0.5 + 0.5', 'env_b', 'i.color.rgb', 'vec3f(keep, pk.r, vis)', 'albedo.rgb'][paintDbg] ?? '';
  // ?peel=<0..2>: the orange peel's strength for a look (0 = off)
  const peelQ = Number(new URLSearchParams(location.search).get('peel') ?? NaN);
  let code = PDBG ? SHADER.replace('return vec4f(fog(rgb, i.uvq.z), a);', `return vec4f(${PDBG}, 1.0);`) : SHADER;
  // ?glassdbg=1: the glass shader's intact glass in magenta (2: its reflection alone), for counts in a test shot
  const glassDbg = Number(new URLSearchParams(location.search).get('glassdbg') ?? 0);
  if (glassDbg === 1) code = code.replace('  return out_;', '  return vec4f(1.0, 0.0, 1.0, 1.0);');
  if (glassDbg === 2) code = code.replace('  return out_;', '  return vec4f(refl, 1.0);');
  if (glassDbg === 3) code = code.replace('  if (g < 0.5) { discard; }', '').replace('  return out_;', '  return vec4f(1.0, 0.0, 1.0, 1.0);');
  // 4: the cockpit test's inputs: red = camF.w (the cockpit camera), green = the distance / 10 (camera units)
  if (glassDbg === 4) code = code.replace('  if (u.camF.w > 0.5 && dot(P, P) < 9.0) { discard; }', '').replace('  return out_;', '  return vec4f(select(0.0, 1.0, u.camF.w > 0.5), clamp(length(P) / 10.0, 0.0, 1.0), 0.0, 1.0);');
  // ?carbias=<-4..2>: the car page's mip bias (negative = sharper: thin seams survive the distance); ?seam=<0..3> (see fs_car)
  const carBias = Number(new URLSearchParams(location.search).get('carbias') ?? NaN);
  if (carBias >= -4 && carBias <= 2) code = code.replace('const P_CAR_BIAS = 0.0;', `const P_CAR_BIAS = ${carBias.toFixed(3)};`);
  const seamQ = Number(new URLSearchParams(location.search).get('seam') ?? NaN);
  if (seamQ >= 0 && seamQ <= 3) code = code.replace('const P_SEAM = 0.85;', `const P_SEAM = ${seamQ.toFixed(3)};`);
  // ?wheelblur=<k>: the rim smear x k (0 off): gpu/tune.ts
  // ?wheelspin=<radians>: a fixed smear for looks (the menus' cars stand still)
  const spinQ = Number(new URLSearchParams(location.search).get('wheelspin') ?? NaN);
  if (spinQ >= 0 && spinQ <= 3) code = code.replace('let ang = min(select(0.0, i.rect.x, i.rect.w == 8.0) * tn.w0.x, 2.6);', `let ang = ${spinQ.toFixed(3)};`);
  if (peelQ >= 0 && peelQ <= 2) code = code.replace('const P_PEEL = 0.5;', `const P_PEEL = ${peelQ.toFixed(3)};`);
  // ?mipcov=<0..1>: a far cutout's alpha gain per mip level (0 = off, the old thinning)
  const mipCov = Number(new URLSearchParams(location.search).get('mipcov') ?? NaN);
  if (mipCov >= 0 && mipCov <= 1) code = code.replace('const P_MIPCOV = 0.25;', `const P_MIPCOV = ${mipCov.toFixed(3)};`);
  if (SAMPLES > 1) code = code.replace('const LANE_A2C = false;', 'const LANE_A2C = true;');
  // FAR1: under MSAA the world's hard cutouts (trees, fences, wire mesh) take their alpha as sample coverage; ?cuta2c=0 = the alpha
  // test as before (always without MSAA). ?cutdbg=1: those pixels magenta where magnified, green where minified.
  const CUT_A2C = SAMPLES > 1 && new URLSearchParams(location.search).get('cuta2c') !== '0';
  if (CUT_A2C) code = code.replace('const CUT_A2C = false;', 'const CUT_A2C = true;');
  if (new URLSearchParams(location.search).get('cutdbg') === '1') code = code.replace('const CUT_DBG = 0;', 'const CUT_DBG = 1;');
  log(`[gpu] FAR1 cutouts: ${CUT_A2C ? 'alpha to coverage' : 'alpha test'}`);
  if (BLOOM) {
    for (const n of ['fs', 'fs_car', 'fs_glass', 'fs_mask', 'fs_wheel']) code = code.replace(`@fragment fn ${n}(i: VO) -> @location(0) vec4f {`, `fn ${n}_b(i: VO) -> vec4f {`);
    code += `
struct MRT { @location(0) c: vec4f, @location(1) g: vec4f };
@fragment fn fs(i: VO) -> MRT { let c = fs_b(i); let far = i.uvq.z == 1.0 || i.uvq.z < 1.0 / 400.0; return MRT(c, select(c, c * tn.w0.y, far)); }
@fragment fn fs_car(i: VO) -> MRT { let c = fs_car_b(i); return MRT(c, c); }
@fragment fn fs_glass(i: VO) -> MRT { let c = fs_glass_b(i); return MRT(c, c); }
@fragment fn fs_mask(i: VO) -> MRT { let c = fs_mask_b(i); return MRT(c, c); }
@fragment fn fs_wheel(i: VO) -> MRT { let c = fs_wheel_b(i); return MRT(c, c); }`;
  }
  const module = device.createShaderModule({ code });
  void module.getCompilationInfo().then(ci => { for (const m of ci.messages) log(`[gpu] shader ${m.type} line ${m.lineNum}: ${m.message}`); });
  const blitModule = device.createShaderModule({ code: BLIT });
  const uboLayout = device.createBindGroupLayout({ entries: [{ binding: 0, visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT, buffer: { type: 'uniform', hasDynamicOffset: true } },
    { binding: 1, visibility: GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } }] });
  // live tuning (gpu/tune.ts): written at every present
  const tuneBuf = device.createBuffer({ size: 1280, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
  const tuneF = new Float32Array(24);
  const writeTune = () => {
    const t = tune;
    tuneF.set([t.hl, 0, t.hlrange, t.hlwidth, t.hlcut, t.hlkick, t.hlsoft, t.hlhot, t.hlwrap, t.hlfringe, t.hlwarm, t.hlforce,
      t.hlh, t.hlfwd, t.hlsep, t.hlvert, t.wheel, t.sun, t.hlsym, t.wheeldbg, t.hlcar, t.hlcarspec, t.hlshadow, 0], 0);
    queue.writeBuffer(tuneBuf, 0, tuneF);
  };
  writeTune();
  const texLayout = device.createBindGroupLayout({ entries: [
    { binding: 0, visibility: GPUShaderStage.FRAGMENT, texture: {} }, { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: {} },
    { binding: 2, visibility: GPUShaderStage.FRAGMENT, texture: {} }, { binding: 3, visibility: GPUShaderStage.FRAGMENT, sampler: {} }] });
  const cubeLayout = device.createBindGroupLayout({ entries: [
    { binding: 0, visibility: GPUShaderStage.FRAGMENT, texture: { viewDimension: 'cube' } }, { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: {} }] });
  const pipeLayout = device.createPipelineLayout({ bindGroupLayouts: [uboLayout, texLayout, cubeLayout] });
  const vbuf = device.createBuffer({ size: VERTEX_BUFFER, usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST });
  const ubo = device.createBuffer({ size: UBO_SLOTS * UBO_ALIGN, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
  const uboGroup = device.createBindGroup({ layout: uboLayout, entries: [{ binding: 0, resource: { buffer: ubo, size: 256 } }, { binding: 1, resource: { buffer: tuneBuf } }] });
  const uboData = new ArrayBuffer(UBO_SLOTS * UBO_ALIGN);
  const uboF = new Float32Array(uboData);

  // The reflection cube (pu_cube.c): HDR, one mip chain, its alpha is the sun mask: the sun's sprites add their light, what stands in front clears it
  const CUBE_SIZE = 256, CUBE_FORMAT: GPUTextureFormat = 'rgba16float', CUBE_MIPS = 9;
  const cubeTex = device.createTexture({ size: [CUBE_SIZE, CUBE_SIZE, 6], format: CUBE_FORMAT, mipLevelCount: CUBE_MIPS, usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_SRC });
  const cubeDepth = device.createTexture({ size: [CUBE_SIZE, CUBE_SIZE], format: 'depth24plus', usage: GPUTextureUsage.RENDER_ATTACHMENT });
  const cubeDepthView = cubeDepth.createView();
  const cubeFace = (face: number, mip: number) => cubeTex.createView({ dimension: '2d', baseArrayLayer: face, arrayLayerCount: 1, baseMipLevel: mip, mipLevelCount: 1 });
  const cubeViews = Array.from({ length: 6 }, (_, f) => Array.from({ length: CUBE_MIPS }, (_, m) => cubeFace(f, m)));
  let capFace = -1, capClear = false, cubeFaces = 0;
  const capBlend = (key: number): GPUBlendState | undefined => {
    const base = BLEND[key & 7];
    if (key & (1 << 14)) return { color: { srcFactor: 'one', dstFactor: 'one' }, alpha: { srcFactor: 'one', dstFactor: 'one' } };
    const keep: GPUBlendComponent = key & (1 << 13) ? { srcFactor: 'zero', dstFactor: 'one-minus-src-alpha' } : { srcFactor: 'zero', dstFactor: 'one' };
    return { color: base ? base.color : { srcFactor: 'one', dstFactor: 'zero' }, alpha: keep };
  };
  // LAMP1: the glow target keeps the additive draws, opaque ones clear it, alpha-blended ones dim it
  const GLOW_KEEP: GPUBlendState = { color: { srcFactor: 'zero', dstFactor: 'one' }, alpha: { srcFactor: 'zero', dstFactor: 'one' } };
  const GLOW_CLEAR: GPUBlendState = { color: { srcFactor: 'zero', dstFactor: 'zero' }, alpha: { srcFactor: 'zero', dstFactor: 'zero' } };
  const GLOW_DIM: GPUBlendState = { color: { srcFactor: 'zero', dstFactor: 'one-minus-src-alpha' }, alpha: { srcFactor: 'zero', dstFactor: 'one' } };
  const glowBlend = (key: number): GPUBlendState => {
    if (key & (1 << 17)) return GLOW_KEEP;
    const m = key & 7;
    return m === 1 ? BLEND[1]! : m === 0 || m === 2 ? GLOW_DIM : m === 3 ? GLOW_KEEP : GLOW_CLEAR;
  };
  const pipes = new Map<number, GPURenderPipeline>();
  const pipeline = (key: number) => {
    let p = pipes.get(key);
    if (p) return p;
    const cap = (key >> 12) & 1;
    const a2c = !cap && SAMPLES > 1 && !!(key & (1 << 19 | 1 << 20));
    const blend = cap ? capBlend(key) : a2c ? A2C_BLEND : key & (1 << 17) ? GLASS_BLEND : BLEND[key & 7], zcmp = (key >> 3) & 7, zwrite = (key >> 6) & 1, cull = (key >> 7) & 3, topo = (key >> 9) & 3, cw = (key >> 11) & 1;
    p = device.createRenderPipeline({
      layout: pipeLayout,
      vertex: { module, entryPoint: 'vs', buffers: [{ arrayStride: VSIZE, attributes: [
        { shaderLocation: 0, offset: 0, format: 'float32x4' }, { shaderLocation: 1, offset: 16, format: 'float32x2' },
        { shaderLocation: 2, offset: 24, format: 'unorm8x4' }, { shaderLocation: 3, offset: 28, format: 'unorm8x4' },
        { shaderLocation: 4, offset: 32, format: 'float32x4' }] }] },
      fragment: { module, entryPoint: cap ? 'fs_cap' : key & (1 << 18) ? 'fs_wheel' : key & (1 << 15) ? 'fs_car' : key & (1 << 16) ? 'fs_mask' : key & (1 << 17) ? 'fs_glass' : 'fs', targets: [{ format: cap ? CUBE_FORMAT : 'rgba8unorm', blend, writeMask: cw ? GPUColorWrite.ALL : 0 },
        ...(BLOOM && !cap ? [{ format: 'rgba8unorm' as GPUTextureFormat, blend: a2c ? GLOW_CLEAR : glowBlend(key), writeMask: cw ? GPUColorWrite.ALL : 0 }] : [])] },
      primitive: { topology: TOPO[topo], cullMode: topo === 0 ? CULL[cull] : 'none', frontFace: 'cw' },
      depthStencil: { format: 'depth24plus', depthWriteEnabled: !!zwrite, depthCompare: DEPTH[zcmp] },
      multisample: { count: cap ? 1 : SAMPLES, alphaToCoverageEnabled: a2c },
    });
    pipes.set(key, p);
    return p;
  };
  // FAR1: a world cutout (the uniform's hard = 1) drawn by the plain shader (no cube face, car page, mask, glass, rim or LANE1 bit)
  // gets the coverage pipeline (bit 20); the shader's fs computes its coverage exactly then
  const cutKey = (key: number, hard: number, cap: boolean) =>
    CUT_A2C && !cap && hard > 0.5 && hard < 1.5 && !(key & (1 << 12 | 0x1F << 15)) ? key | 1 << 20 : key;
  const samplers = new Map<number, GPUSampler>();
  const sampler = (key: number) => {
    let s = samplers.get(key);
    if (s) return s;
    const linear = key & 1, cs = (key >> 1) & 3, ct = (key >> 3) & 3, mips = (key >> 5) & 1;
    s = device.createSampler({
      addressModeU: ADDR[cs], addressModeV: ADDR[ct],
      magFilter: linear ? 'linear' : 'nearest', minFilter: linear ? 'linear' : 'nearest', mipmapFilter: linear ? 'linear' : 'nearest',
      lodMinClamp: 0, lodMaxClamp: mips ? 32 : 0, maxAnisotropy: linear ? 16 : 1,
    });
    samplers.set(key, s);
    return s;
  };

  const white = device.createTexture({ size: [1, 1], format: 'rgba8unorm', usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST });
  const uploads = new Uploads(device);
  uploads.write(white, 0, 0, 0, 1, 1, 4, new Uint8Array([255, 255, 255, 255]), 0); uploads.flush();
  interface T { id?: number; tex: GPUTexture; groups: Map<number, GPUBindGroup>; levels: number; paint?: GPUTexture }
  const textures = new Map<number, T>();
  const whiteT: T = { tex: white, groups: new Map(), levels: 1 };
  const noPaint = device.createTexture({ size: [1, 1], format: 'rg8unorm', usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST });
  const paintSampler = device.createSampler({ magFilter: 'linear', minFilter: 'linear', mipmapFilter: 'linear' });
  // pt: the texture whose paint map goes with it (the page itself, or the car page under the game's reflection pass)
  // own: binding 2 is pt's colour texture itself, not its paint map (NIGHT3's window maps, r_web.c night windows: bit 30 of the
  // bind's second id). A group of t that holds another texture pt is cached under pt's id: crossIds, dropRefs.
  const crossIds = new Set<number>();
  const dropRefs = (id: number) => {
    if (!crossIds.delete(id)) return;
    for (const o of textures.values()) for (const k of [...o.groups.keys()]) if (k >= 4096 && Math.floor(k / 4096) === id) o.groups.delete(k);
  };
  const group = (t: T, key: number, pt: T | undefined, own = false) => {
    const gk = key + (pt ? (own ? 3 : pt === t ? 1 : 2) * 1024 : 0) + (pt && pt !== t ? 4096 * (pt.id ?? 0) : 0);
    let g = t.groups.get(gk);
    if (!g) {
      g = device.createBindGroup({ layout: texLayout, entries: [{ binding: 0, resource: t.tex.createView() }, { binding: 1, resource: sampler(key) },
        { binding: 2, resource: (own && pt ? pt.tex : (pt?.paint ?? noPaint)).createView() }, { binding: 3, resource: paintSampler }] });
      t.groups.set(gk, g);
      if (pt && pt !== t && pt.id) crossIds.add(pt.id);
    }
    return g;
  };
  const cubeSampler = device.createSampler({ magFilter: 'linear', minFilter: 'linear', mipmapFilter: 'linear' });
  const dummyCube = device.createTexture({ size: [1, 1, 6], format: CUBE_FORMAT, usage: GPUTextureUsage.TEXTURE_BINDING });
  const cubeGroup = device.createBindGroup({ layout: cubeLayout, entries: [{ binding: 0, resource: cubeTex.createView({ dimension: 'cube' }) }, { binding: 1, resource: cubeSampler }] });
  const dummyCubeGroup = device.createBindGroup({ layout: cubeLayout, entries: [{ binding: 0, resource: dummyCube.createView({ dimension: 'cube' }) }, { binding: 1, resource: cubeSampler }] });

  // the texture's lower levels from level 0 (a partial update of a streamed texture)
  const genSampler = device.createSampler({ magFilter: 'linear', minFilter: 'linear' });
  const blitLayout = device.createBindGroupLayout({ entries: [
    { binding: 0, visibility: GPUShaderStage.FRAGMENT, texture: {} }, { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: {} }] });
  const blitPipeLayout = device.createPipelineLayout({ bindGroupLayouts: [blitLayout] });
  const blitPipe = (format: GPUTextureFormat) => device.createRenderPipeline({ layout: blitPipeLayout,
    vertex: { module: blitModule, entryPoint: 'vs' }, fragment: { module: blitModule, entryPoint: 'fs', targets: [{ format }] }, primitive: { topology: 'triangle-list' } });
  const genPipe = blitPipe('rgba8unorm'), presentPipe = blitPipe(canvasFormat), cubeMipPipe = blitPipe(CUBE_FORMAT);
  // The reflection cube's mip chain is drawn anew every frame (6 faces x 8 mips). Its bind groups are made once: Firefox (D3D12) holds about
  // 64 KB for each until its garbage collector runs, 48 new ones a frame filled the graphics memory in minutes ("Out of memory", device lost).
  const cubeMipGroups: (GPUBindGroup | undefined)[] = [];
  const cubeMipGroup = (f: number, m: number) => cubeMipGroups[f * CUBE_MIPS + m] ??= device.createBindGroup({ layout: blitLayout, entries: [{ binding: 0, resource: cubeViews[f][m] }, { binding: 1, resource: genSampler }] });
  const makePresentGroup = () => device.createBindGroup({ layout: blitLayout, entries: [{ binding: 0, resource: colorView }, { binding: 1, resource: genSampler }] });
  let presentGroup = makePresentGroup();
  // ?bloomdbg=1: the composite shows the bloom alone (2: the glow target as the scene left it)
  const bloomDbg = Number(new URLSearchParams(location.search).get('bloomdbg') ?? 0);
  let bloomCode = BLOOM_WGSL;
  if (bloomDbg === 1) bloomCode = bloomCode.replace('return vec4f(c + b * (vec3f(1.0) - c * 0.5), 1.0);', 'return vec4f(b, 1.0);');
  const bloomModule = BLOOM ? device.createShaderModule({ code: bloomCode }) : null;
  if (bloomModule) void bloomModule.getCompilationInfo().then(ci => { for (const m of ci.messages) log(`[gpu] bloom shader ${m.type} line ${m.lineNum}: ${m.message}`); });
  const bloomLayout = device.createBindGroupLayout({ entries: [
    { binding: 0, visibility: GPUShaderStage.FRAGMENT, texture: {} }, { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: {} },
    { binding: 2, visibility: GPUShaderStage.FRAGMENT, texture: {} }, { binding: 3, visibility: GPUShaderStage.FRAGMENT, texture: {} },
    { binding: 4, visibility: GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } }] });
  const bloomBuf = device.createBuffer({ size: 32, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
  const bloomF = new Float32Array(8);
  const bloomPipeLayout = device.createPipelineLayout({ bindGroupLayouts: [bloomLayout] });
  const bloomPipe = (entry: string, format: GPUTextureFormat) => device.createRenderPipeline({ layout: bloomPipeLayout,
    vertex: { module: bloomModule!, entryPoint: 'vs' }, fragment: { module: bloomModule!, entryPoint: entry, targets: [{ format }] }, primitive: { topology: 'triangle-list' } });
  // the wide halo is added onto the tight blur (one, one)
  const bloomPipeAdd = () => device.createRenderPipeline({ layout: bloomPipeLayout,
    vertex: { module: bloomModule!, entryPoint: 'vs' }, fragment: { module: bloomModule!, entryPoint: 'fs_bv2', targets: [{ format: 'rgba16float',
      blend: { color: { srcFactor: 'one', dstFactor: 'one' }, alpha: { srcFactor: 'one', dstFactor: 'one' } } }] }, primitive: { topology: 'triangle-list' } });
  const bp = bloomModule ? { down: bloomPipe('fs_down', 'rgba16float'), bh: bloomPipe('fs_bh', 'rgba16float'), bv: bloomPipe('fs_bv', 'rgba16float'),
    bh2: bloomPipe('fs_bh2', 'rgba16float'), bv2: bloomPipe('fs_bv2', 'rgba16float'),
    streak: bloomPipe('fs_streak', 'rgba16float'), comp: bloomPipe('fs_comp', 'rgba8unorm'), add: bloomPipeAdd() } : null;
  const bg = (a: GPUTextureView, b?: GPUTextureView, c?: GPUTextureView) => device.createBindGroup({ layout: bloomLayout, entries: [
    { binding: 0, resource: a }, { binding: 1, resource: genSampler }, { binding: 2, resource: b ?? a }, { binding: 3, resource: c ?? a }, { binding: 4, resource: { buffer: bloomBuf } }] });
  const makeBloomGroups = () => bloom ? { down: bg(bloom.glowView), bh: bg(bloom.av), bv: bg(bloom.bv), streak: bg(bloom.av), wide: bg(bloom.wv),
    comp: bloomDbg === 2 ? bg(bloom.glowView, bloom.glowView, bloom.glowView) : bg(colorView, bloom.av, bloom.sv), show: device.createBindGroup({ layout: blitLayout, entries: [{ binding: 0, resource: bloom.fv }, { binding: 1, resource: genSampler }] }) } : null;
  let bloomGroups = makeBloomGroups();
  const runBloom = (enc: GPUCommandEncoder) => {
    if (!bloom || !bp || !bloomGroups) return;
    bloomF.set([tune.bloom, tune.gain, tune.streak, tune.wide, tune.sthr, tune.slen, 0, 0]);
    queue.writeBuffer(bloomBuf, 0, bloomF);
    const step = (pipe: GPURenderPipeline, group: GPUBindGroup, view: GPUTextureView, load: GPULoadOp = 'clear') => {
      const p = enc.beginRenderPass({ colorAttachments: [{ view, loadOp: load, storeOp: 'store', clearValue: [0, 0, 0, 0] }], timestampWrites: timer?.pass('bloom') });
      p.setPipeline(pipe); p.setBindGroup(0, group); p.draw(3); p.end();
    };
    step(bp.down, bloomGroups.down, bloom.av);           // glow -> a (quarter)
    step(bp.streak, bloomGroups.streak, bloom.sv);       // a -> streak
    step(bp.bh2, bloomGroups.bh, bloom.wv);              // a -> w (wide, horizontal)
    step(bp.bh, bloomGroups.bh, bloom.bv);               // a -> b (tight, horizontal)
    step(bp.bv, bloomGroups.bv, bloom.av);               // b -> a (tight)
    step(bp.add, bloomGroups.wide, bloom.av, 'load');    // a += vertical(w) (wide halo)
    step(bp.comp, bloomGroups.comp, bloom.fv);
  };
  // gpuLoad (?gpuload=<n>, development servers): the composite pass 16n times more, a slower GPU for the tests; the cost goes with the pixels
  const fakeLoad = (enc: GPUCommandEncoder) => {
    if (!bloom || !bp || !bloomGroups) return;
    const p = enc.beginRenderPass({ colorAttachments: [{ view: bloom.fv, loadOp: 'load', storeOp: 'store' }], timestampWrites: timer?.pass('bloom') });
    p.setPipeline(bp.comp); p.setBindGroup(0, bloomGroups.comp); for (let k = 0; k < 16; k++) p.draw(3); p.end();
  };
  const genMips = (t: T) => {
    uploads.flush();
    const enc = device.createCommandEncoder();
    for (let l = 1; l < t.levels; l++) {
      const pass = enc.beginRenderPass({ colorAttachments: [{ view: t.tex.createView({ baseMipLevel: l, mipLevelCount: 1 }), loadOp: 'clear', storeOp: 'store', clearValue: [0, 0, 0, 0] }] });
      pass.setPipeline(genPipe);
      pass.setBindGroup(0, device.createBindGroup({ layout: blitLayout, entries: [{ binding: 0, resource: t.tex.createView({ baseMipLevel: l - 1, mipLevelCount: 1 }) }, { binding: 1, resource: genSampler }] }));
      pass.draw(3);
      pass.end();
    }
    queue.submit([enc.finish()]);
  };

  const sab = memory.buffer as unknown as SharedArrayBuffer;
  const ring = new Int32Array(sab, ptr, 6 + 3 * 8 + 2 + 3 + 4 + 1 + 1);
  const segCount = ring[1];
  let nextSeg = 0;
  const stats: RendererStats = { jsSum: 0, jsMax: 0, gapMax: 0, slow: 0, submitMax: 0, frames: 0, segments: 0, draws: 0, lastDraws: 0, lastVerts: 0, textures: 0, timer,
    gaps: new Uint32Array(200), jsAll: 0, setScale: s => { scale = s; refit = true; },
    game: { display: us => { ring[39] = us; }, flags: () => Atomics.load(ring, 34), frames: () => ring[32], workUs: () => ring[33],
            track: () => { let t = ''; for (let i = 0; i < 16; i++) { const c = ring[35 + (i >> 2)] >> (i & 3) * 8 & 255; if (!c) break; t += String.fromCharCode(c); } return t.replace(/[^\w-]/g, ''); } },
    adapter: [info?.vendor, info?.architecture, info?.description].filter(Boolean).join(' ') || '?', rafs: 0, blocked: 0, doneSum: 0, W, H, shots: new Map(), shotNext: false, grab: null, shotVideo: new URLSearchParams(location.search).has('shotvideo'),
    onDeviceLost: null,
    // the race's mode is wider than the menus' 640 x 480 and comes with its loading screen; the race's flag with its first frame
    where: () => { const race = !!(stats.game.flags() & RACE); return { stage: race ? 'race' : lw > 640 ? 'loading' : 'menu', track: race ? stats.game.track() : '', up: uploads.recent() }; } };
  onDeviceLost = msg => stats.onDeviceLost?.(msg);
  const shotSet = new Set(wantShots);
  let lw = 640, lh = 480;
  // the element takes the shape of the game's mode; the canvas behind it keeps its size, so a 4:3 menu fills the wide canvas and
  // shows undistorted, and the mouse and the focus outline keep mapping the element's box to the game's screen
  // a mode within 1 % of the window's shape fills it, the race then has no thin bars from rounding its width
  const setShape = (w: number, h: number) => {
    const fill = Math.abs(w / h / (innerWidth / Math.max(1, innerHeight)) - 1) < 0.01;
    canvas.style.aspectRatio = fill ? 'auto' : `${w} / ${h}`;
    canvas.style.width = fill ? '100%' : '';
  };
  setShape(lw, lh);
  // for the game: the mode its next race starts with (r_web.c r_window_mode)
  // while the window's edge is dragged the targets stay: new ones once its size has held for REFIT_MS, the picture is scaled till then
  const REFIT_MS = 200;
  let refit = true, refitAt = 0, frameStart = true, scale = 1;
  const putWindow = () => { const [w, h] = raceMode(); Atomics.store(ring, 30, w); Atomics.store(ring, 31, h); setShape(lw, lh); refit = true; refitAt = performance.now() + REFIT_MS; };
  putWindow();
  addEventListener('resize', putWindow);

  // a segment: its uploads first, then its draws in one pass
  let frameJs = 0, lastPresentAt = 0;
  const cubeLog = new URLSearchParams(location.search).has('cubelog');
  let cubeRead = -1;
  // new targets for the game's screen in this window; the old ones go after this segment's work
  const retarget = (toFree: GPUTexture[]) => {
    refit = false;
    const [nw, nh] = fitTarget(lw, lh, scale);
    if (nw === W && nh === H) return;
    toFree.push(colorTex, depthTex); if (msTex) toFree.push(msTex);
    W = nw; H = nh; canvas.width = W; canvas.height = H; stats.W = W; stats.H = H;
    ({ colorTex, msTex, depthTex, colorView, depthView, drawView } = makeTargets());
    if (bloom) toFree.push(...bloom.all);
    bloom = makeBloom(); bloomGroups = makeBloomGroups(); glowClear = true;
    presentGroup = makePresentGroup();
    log(`[gpu] screen ${lw}x${lh} drawn at ${W}x${H}`);
  };
  const runSegment = (s: number) => {
    const t0 = performance.now();
    const b = 6 + s * 8;
    const words = ring[b + 1], vtxBytes = ring[b + 2], cmdPtr = ring[b + 5] >>> 0, vtxPtr = ring[b + 6] >>> 0, upPtr = ring[b + 7] >>> 0;
    const buffer = memory.buffer as unknown as SharedArrayBuffer;
    const cmd = new Uint32Array(buffer, cmdPtr, words), cf = new Float32Array(buffer, cmdPtr, words);
    const mem = new Uint8Array(buffer);
    if (vtxBytes) queue.writeBuffer(vbuf, 0, buffer as unknown as ArrayBuffer, vtxPtr, vtxBytes);
    const enc = device.createCommandEncoder();
    let pass: GPURenderPassEncoder | null = null;
    let present = false, draws = 0, verts = 0, ubos = 0;
    let read: { seq: number; x: number; y: number; w: number; h: number; px: number; done: number } | null = null;
    const toFree: GPUTexture[] = [];
    let curTex: T = whiteT, curSampler = 0, bindDirty = true, pipeKey = -1, curPaint: T | undefined, curOwn = false;
    // FAR1: the pipeline is set at the draw, from the game's key (pipeKey) and the draw's cutout flag (the uniform's hard)
    let setKey = -1, curHard = 0;
    let sc = [0, 0, lw, lh], scDirty = true, uboOff = 0;
    if (refit && frameStart && t0 >= refitAt) retarget(toFree);   // a resized window: between two frames
    const begin = () => {
      if (pass) return pass;
      const load: GPULoadOp = capFace >= 0 && capClear ? 'clear' : 'load';
      capClear = false;
      const att: GPURenderPassColorAttachment[] = [{ view: capFace >= 0 ? cubeViews[capFace][0] : drawView, loadOp: load, storeOp: 'store', clearValue: [0, 0, 0, 0] }];
      if (bloom && capFace < 0) { att.push({ view: bloom.glowDraw, loadOp: glowClear ? 'clear' : 'load', storeOp: 'store', clearValue: [0, 0, 0, 0] }); glowClear = false; }
      pass = enc.beginRenderPass({
        colorAttachments: att,
        depthStencilAttachment: { view: capFace >= 0 ? cubeDepthView : depthView, depthLoadOp: load, depthClearValue: 1, depthStoreOp: 'store' },
        timestampWrites: timer?.pass(capFace >= 0 ? 'cube' : 'scene'),
      });
      pass.setVertexBuffer(0, vbuf);
      pass.setBindGroup(2, capFace >= 0 ? dummyCubeGroup : cubeGroup);
      setKey = -1; bindDirty = true; scDirty = true;
      return pass;
    };
    for (let i = 0; i < words;) {
      const op = cmd[i++];
      switch (op) {
        case C.VIDEO: {
          if (stats.shotVideo && cmd[i] > lw) for (const k of [1, 2, 3, 6, 12]) shotSet.add(stats.frames + k);
          const nw = cmd[i++], nh = cmd[i++];
          if (nw !== lw || nh !== lh) setShape(nw, nh);
          lw = nw; lh = nh; scDirty = true;
          if (pass) { (pass as GPURenderPassEncoder).end(); pass = null; }
          retarget(toFree);
          break; }
        case C.TEX_CREATE: {
          const id = cmd[i], w = cmd[i + 1], h = cmd[i + 2], levels = cmd[i + 3]; i += 4;
          const old = textures.get(id);
          dropRefs(id);
          if (old) toFree.push(old.tex);
          if (old?.paint) toFree.push(old.paint);
          textures.set(id, { id, tex: device.createTexture({ size: [w, h], format: 'rgba8unorm', mipLevelCount: levels,
            usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST | GPUTextureUsage.RENDER_ATTACHMENT }), groups: new Map(), levels });
          break; }
        case C.TEX_DESTROY: {
          const id = cmd[i++], t = textures.get(id);
          dropRefs(id);
          if (t) { toFree.push(t.tex); if (t.paint) toFree.push(t.paint); textures.delete(id); }
          break; }
        case C.TEX_WRITE: {
          const id = cmd[i], level = cmd[i + 1], x = cmd[i + 2], y = cmd[i + 3], w = cmd[i + 4], h = cmd[i + 5], ofs = cmd[i + 6]; i += 7;
          const t = textures.get(id);
          if (t) uploads.write(t.tex, level, x, y, w, h, 4, mem, upPtr + ofs);
          break; }
        case C.PAINT: {
          const id = cmd[i], w = cmd[i + 1], h = cmd[i + 2], ofs = cmd[i + 3]; i += 4;
          const t = textures.get(id);
          if (t) {
            if (t.paint) toFree.push(t.paint);
            t.paint = undefined;
            if (w) {
              t.paint = device.createTexture({ size: [w, h], format: 'rg8unorm', usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST });
              uploads.write(t.paint, 0, 0, 0, w, h, 2, mem, upPtr + ofs);
            }
            t.groups.clear();
            for (const o of textures.values()) if (o !== t) for (const k of [...o.groups.keys()]) if (k >= 4096) o.groups.delete(k);
          }
          break; }
        case C.TEX_GENMIPS: { const t = textures.get(cmd[i++]); if (t) genMips(t); break; }
        case C.SCISSOR: sc = [cmd[i], cmd[i + 1], cmd[i + 2], cmd[i + 3]]; i += 4; scDirty = true; break;
        case C.PIPE: pipeKey = cmd[i++]; break;
        case C.BIND: { const id = cmd[i++]; curSampler = cmd[i++]; const pid = cmd[i++] & 0x7fffffff; curTex = (id && textures.get(id)) || whiteT;
          curOwn = (pid & 0x40000000) !== 0; curPaint = pid ? textures.get(pid & 0x3fffffff) : undefined; bindDirty = true; break; }
        case C.UNIFORM: {
          if (ubos < UBO_SLOTS) {
            uboOff = ubos * UBO_ALIGN;
            uboF.set(cf.subarray(i, i + 64), uboOff / 4);
            ubos++;
            begin().setBindGroup(0, uboGroup, [uboOff]);
          }
          curHard = cf[i + 10];
          i += 64;
          break; }
        // HEAD2: the other cars' boxes for the beams' shadows, after the tuning in the tune buffer (renderer T.nb, T.bx)
        case C.HEADBOX: queue.writeBuffer(tuneBuf, 96, cf, i, 4 + 192); i += 4 + 192; break;
        // LAMP2: the other cars' lamps at night, after the boxes (renderer T.nl at 880, T.bl)
        case C.BOTLAMP: queue.writeBuffer(tuneBuf, 880, cf, i, 4 + 72); i += 4 + 72; break;
        case C.DRAW: {
          const first = cmd[i++], count = cmd[i++], p = begin();
          const key = cutKey(pipeKey, curHard, capFace >= 0);
          if (key !== setKey) { p.setPipeline(pipeline(key)); setKey = key; }
          if (bindDirty) { p.setBindGroup(1, group(curTex, curSampler, curPaint, curOwn)); bindDirty = false; }
          if (scDirty) {
            const tw = capFace >= 0 ? CUBE_SIZE : W, th = capFace >= 0 ? CUBE_SIZE : H;
            const x0 = Math.max(0, Math.floor(sc[0] * tw / lw)), y0 = Math.max(0, Math.floor(sc[1] * th / lh));
            const x1 = Math.min(tw, Math.floor((sc[2] | 0) * tw / lw)), y1 = Math.min(th, Math.floor((sc[3] | 0) * th / lh));
            p.setScissorRect(Math.min(x0, tw), Math.min(y0, th), Math.max(0, x1 - x0), Math.max(0, y1 - y0));
            scDirty = false;
          }
          p.draw(count, 1, first);
          draws++; verts += count;
          break; }
        case C.PRESENT: present = true; break;
        case C.TARGET: {
          if (pass) { (pass as GPURenderPassEncoder).end(); pass = null; }
          capFace = cmd[i++] | 0; capClear = capFace >= 0; setKey = -1; scDirty = true;
          break; }
        case C.CUBE_MIPS: {
          const f = cmd[i++];
          for (let m = 1; m < CUBE_MIPS; m++) {
            const mp = enc.beginRenderPass({ colorAttachments: [{ view: cubeViews[f][m], loadOp: 'clear', storeOp: 'store', clearValue: [0, 0, 0, 0] }] });
            mp.setPipeline(cubeMipPipe);
            mp.setBindGroup(0, cubeMipGroup(f, m - 1));
            mp.draw(3); mp.end();
          }
          cubeFaces++;
          if (cubeLog && cubeFaces % 360 < 6) cubeRead = f;
          break; }
        case C.READRECT: { read = { seq: cmd[i], x: cmd[i + 1] | 0, y: cmd[i + 2] | 0, w: cmd[i + 3], h: cmd[i + 4], px: cmd[i + 5], done: cmd[i + 6] }; i += 7; break; }
        default: log(`[gpu] unknown command ${op} at ${i - 1} of ${words}`); i = words; break;
      }
    }
    if (ubos) queue.writeBuffer(ubo, 0, uboData, 0, ubos * UBO_ALIGN);
    const cubeRb = cubeRead >= 0 && !pass ? { f: cubeRead, b: device.createBuffer({ size: 256 * 16, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ }) } : null;
    if (cubeRb) { enc.copyTextureToBuffer({ texture: cubeTex, mipLevel: 4, origin: [0, 0, cubeRb.f] }, { buffer: cubeRb.b, bytesPerRow: 256 }, [16, 16]); cubeRead = -1; }
    (pass as GPURenderPassEncoder | null)?.end();
    stats.segments++; stats.draws += draws; stats.lastDraws = draws; stats.lastVerts = verts;
    if (present || read) resolve(enc);
    if (present) {
      const frame = ++stats.frames;
      const view = ctx.getCurrentTexture().createView();
      // the race only (its mode is wider than the menus' 640 x 480): the showroom's light panels are large additive walls
      writeTune();
      const bloomNow = !!bloomGroups && lw > 640;
      if (bloomNow) runBloom(enc);
      if (bloomNow) for (let k = 0; k < gpuLoad; k++) fakeLoad(enc);
      const out = enc.beginRenderPass({ colorAttachments: [{ view, loadOp: 'clear', storeOp: 'store', clearValue: [0, 0, 0, 1] }], timestampWrites: timer?.pass('present') });
      out.setPipeline(presentPipe); out.setBindGroup(0, bloomNow ? bloomGroups!.show : presentGroup); out.draw(3); out.end();
      glowClear = true;
      if (shotSet.has(frame) || stats.shotNext || stats.grab) {
        const grab = stats.shotNext || shotSet.has(frame) ? null : stats.grab; if (grab) stats.grab = null;
        stats.shotNext = false;
        const sw = W, sh = H, row = ((sw * 4 + 255) >> 8) << 8;
        const rb = device.createBuffer({ size: row * sh, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ });
        enc.copyTextureToBuffer({ texture: bloomNow ? bloom!.finalTex : colorTex }, { buffer: rb, bytesPerRow: row }, [sw, sh]);
        void queue.onSubmittedWorkDone().then(async () => {
          await rb.mapAsync(GPUMapMode.READ);
          const src = new Uint8Array(rb.getMappedRange()), px = new Uint8Array(sw * sh * 4);
          for (let y = 0; y < sh; y++) px.set(src.subarray(y * row, y * row + sw * 4), y * sw * 4);
          if (grab) grab(px.buffer, sw, sh); else stats.shots.set(frame, px.buffer); rb.destroy();
        });
      }
    }
    // the lens flare's pixels (r_readrect): the last command of its segment, after the pass; RGB565 like a Glide frame read
    let readBack: (() => void) | null = null;
    if (read) {
      const { seq, x, y, w, h, px, done } = read as { seq: number; x: number; y: number; w: number; h: number; px: number; done: number };
      const sx = (v: number) => Math.floor(v * W / lw), sy = (v: number) => Math.floor(v * H / lh);
      const x0 = Math.max(0, sx(x)), y0 = Math.max(0, sy(y)), x1 = Math.min(W, Math.max(sx(x + w), sx(x) + 1)), y1 = Math.min(H, Math.max(sy(y + h), sy(y) + 1));
      const finish = (data: Uint8Array | null, row: number) => {
        const out = new Uint16Array(memory.buffer as unknown as SharedArrayBuffer, px, w * h);
        for (let j = 0; j < h; j++) for (let k = 0; k < w; k++) {
          const tx = sx(x + k), ty = sy(y + j);
          if (!data || tx < x0 || tx >= x1 || ty < y0 || ty >= y1) { out[j * w + k] = 0; continue; }
          const o = (ty - y0) * row + (tx - x0) * 4;
          out[j * w + k] = (data[o] >> 3) << 11 | (data[o + 1] >> 2) << 5 | data[o + 2] >> 3;
        }
        const d = new Int32Array(memory.buffer as unknown as SharedArrayBuffer, done, 1);
        Atomics.store(d, 0, seq); Atomics.notify(d, 0);
      };
      if (x1 <= x0 || y1 <= y0) readBack = () => finish(null, 0);
      else {
        const row = (((x1 - x0) * 4 + 255) >> 8) << 8;
        const rb = device.createBuffer({ size: row * (y1 - y0), usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ });
        enc.copyTextureToBuffer({ texture: colorTex, origin: [x0, y0] }, { buffer: rb, bytesPerRow: row }, [x1 - x0, y1 - y0]);
        readBack = () => { void rb.mapAsync(GPUMapMode.READ).then(() => { finish(new Uint8Array(rb.getMappedRange()), row); rb.destroy(); }, () => { finish(null, 0); rb.destroy(); }); };
      }
    }
    const timed = present && timer ? timer.frame(enc) : null;
    const ts = performance.now();
    uploads.flush();
    queue.submit([enc.finish()]);
    timed?.();
    const te = performance.now();
    if (te - ts > stats.submitMax) stats.submitMax = te - ts;
    frameJs += te - t0;
    frameStart = present;
    if (present) {
      stats.jsSum += frameJs; stats.jsAll += frameJs; if (frameJs > stats.jsMax) stats.jsMax = frameJs; frameJs = 0;
      if (lastPresentAt) { const gap = te - lastPresentAt; if (gap > stats.gapMax) stats.gapMax = gap; if (gap > 25) stats.slow++; stats.gaps[Math.min(199, gap | 0)]++; }
      lastPresentAt = te;
    }
    readBack?.();
    if (cubeRb) void cubeRb.b.mapAsync(GPUMapMode.READ).then(() => {
      const h = new Uint16Array(cubeRb.b.getMappedRange());
      const half = (v: number) => { const e = (v >> 10) & 31, m = v & 1023, s = v & 0x8000 ? -1 : 1; return s * (e === 0 ? m / 16777216 : e === 31 ? 65536 : Math.pow(2, e - 15) * (1 + m / 1024)); };
      let r = 0, g = 0, b = 0, peak = 0, amax = 0, n = 0;
      for (let y = 0; y < 16; y++) for (let x = 0; x < 16; x++) {
        const o = (y * 256 + x * 8) / 2, R = half(h[o]), G = half(h[o + 1]), B = half(h[o + 2]), A = half(h[o + 3]);
        r += R; g += G; b += B; n++; peak = Math.max(peak, R, G, B); amax = Math.max(amax, A);
      }
      log(`[cube] face ${cubeRb.f}: mean ${(r / n).toFixed(3)} ${(g / n).toFixed(3)} ${(b / n).toFixed(3)}, peak ${peak.toFixed(2)}, sun alpha ${amax.toFixed(2)}, faces done ${cubeFaces}`);
      cubeRb.b.destroy();
    });
    for (const t of toFree) t.destroy();
    stats.textures = textures.size;
    return present;
  };

  // Segments that only upload run as soon as they come; one present per display frame.
  let inflight = 0;
  const drain = (mayPresent: boolean) => {
    for (;;) {
      const b = 6 + nextSeg * 8;
      if (Atomics.load(ring, b) !== 1) return;
      if (ring[b + 4] && !mayPresent) return;
      const present = runSegment(nextSeg);
      Atomics.store(ring, b, 0);
      Atomics.notify(ring, b);
      Atomics.add(ring, 3, 1);
      nextSeg = (nextSeg + 1) % segCount;
      if (present) {
        Atomics.add(ring, 5, 1);
        Atomics.notify(ring, 5);
        inflight++;
        const t = performance.now();
        void queue.onSubmittedWorkDone().then(() => { inflight--; stats.doneSum += performance.now() - t; });
        return;
      }
    }
  };
  let lastRaf = performance.now();
  const onFrame = () => { lastRaf = performance.now(); requestAnimationFrame(onFrame); stats.rafs++; if (inflight < 3) drain(true); else stats.blocked++; };
  requestAnimationFrame(onFrame);
  // uploads while no display frame comes, and a page in the background: rAF stops there, the game must not. A visible page whose
  // display frames stop too (a sleeping monitor under headless Chrome) presents from here after 250 ms without one.
  let lastPresentCheck = performance.now();
  const noFrames = () => {
    const now = performance.now();
    drain((document.hidden || now - lastRaf > 250) && now - lastPresentCheck > 100);
    if (now - lastPresentCheck > 100) lastPresentCheck = now;
  };
  setInterval(noFrames, 4);
  // the timers of a hidden page run once a second: the game waited that long for every frame, so its race stood and jumped for the others
  {
    const ticker = new Worker(new URL('/host/ticker.js', import.meta.url), { type: 'module', name: 'ticker' });
    ticker.onmessage = noFrames;
    const follow = () => ticker.postMessage(document.hidden ? 16 : 0);
    document.addEventListener('visibilitychange', follow); follow();
  }
  return stats;
}
