// The game's icon on a phone's Home Screen (index.html, apple-touch-icon: iPhones take a PNG only), drawn here: a night road
// to the horizon with a red sky line. Nothing of the original game in it.
import zlib from 'node:zlib';

const mix = (a, b, t) => a.map((v, i) => v + (b[i] - v) * Math.max(0, Math.min(1, t)));
/** the colour at x, y in 0..1 */
function colour(x, y) {
  const H = 0.46, dx = x - 0.5;
  if (y < H) {
    // the sky: black to red at the horizon, half a yellow sun on it
    if (Math.hypot(dx, y - H) < 0.17) return mix([255, 204, 0], [255, 120, 20], (y - H + 0.17) / 0.17);
    return mix([12, 12, 16], [200, 16, 46], (y / H) ** 2.2);
  }
  const d = (y - H) / (1 - H), half = 0.03 + 0.47 * d, u = dx / half;      // d: 0 horizon .. 1 near; u: -1..1 over the road
  if (Math.abs(u) > 1) return mix([60, 10, 18], [18, 18, 22], d * 1.6);
  if (Math.abs(u) > 0.9) return [232, 230, 227];                            // edge lines
  if (Math.abs(u) < 0.055 && (0.55 / (d + 0.08)) % 1 < 0.55) return [232, 230, 227];    // the dashed middle
  return mix([70, 72, 80], [38, 40, 46], d);
}
export function touchIcon(size = 180) {
  const S = 4, rows = [];
  for (let y = 0; y < size; y++) {
    const row = Buffer.alloc(1 + size * 3);
    for (let x = 0; x < size; x++) {
      const sum = [0, 0, 0];
      for (let k = 0; k < S * S; k++) colour((x + (k % S + 0.5) / S) / size, (y + ((k / S | 0) + 0.5) / S) / size).forEach((v, i) => { sum[i] += v; });
      sum.forEach((v, i) => { row[1 + x * 3 + i] = Math.round(v / (S * S)); });
    }
    rows.push(row);
  }
  const chunk = (type, data) => {
    const body = Buffer.concat([Buffer.from(type), data]), out = Buffer.alloc(body.length + 8);
    out.writeUInt32BE(data.length, 0); body.copy(out, 4); out.writeUInt32BE(zlib.crc32(body), body.length + 4);
    return out;
  };
  const head = Buffer.alloc(13); head.writeUInt32BE(size, 0); head.writeUInt32BE(size, 4); head[8] = 8; head[9] = 2;    // 8 bits, RGB
  return Buffer.concat([Buffer.from([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]), chunk('IHDR', head), chunk('IDAT', zlib.deflateSync(Buffer.concat(rows), { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}
