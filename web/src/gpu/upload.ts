// UP1 (docs/tasks/UP1-texture-uploads.md): pictures into textures by copies that start on 512 bytes of the buffer and have rows of 256.
// queue.writeTexture leaves the place in the buffer to the browser: Chrome 154-161 packs the pictures one after another where the driver says
// it can (D3D12 "unrestricted pitch"), and many such copies at once hang Intel's Gen12 and Xe-LPG drivers (crbug.com/581018327,
// DXGI_ERROR_DEVICE_HUNG). An aligned copy is the ordinary one of every driver. And no more than BATCH of them in one submit.
const START = 512, ROW = 256, BATCH = 64, BATCH_BYTES = 8 << 20;

const up = (v: number, to: number) => Math.ceil(v / to) * to;

export class Uploads {
  /** pictures sent, by the second (the last eight, the ninth takes the first one's place) */
  private seconds = new Uint32Array(8); private second = 0;
  private cpu = new Uint8Array(1 << 20);
  private buf: GPUBuffer | null = null;
  private used = 0;
  private list: { texture: GPUTexture; level: number; x: number; y: number; w: number; h: number; offset: number; row: number }[] = [];
  constructor(private device: GPUDevice) {}

  /** a picture of w x h, bpp bytes a texel, packed at src[ofs]; it is taken over at once and reaches the queue with flush() */
  write(texture: GPUTexture, level: number, x: number, y: number, w: number, h: number, bpp: number, src: Uint8Array, ofs: number): void {
    const bytes = w * bpp, row = up(bytes, ROW), size = row * h;
    if (this.list.length >= BATCH || (this.used && this.used + size > BATCH_BYTES)) this.flush();
    const offset = this.used;
    if (offset + size > this.cpu.length) {
      const n = new Uint8Array(up(offset + size, 1 << 20));
      n.set(this.cpu.subarray(0, offset)); this.cpu = n;
    }
    if (row === bytes) this.cpu.set(src.subarray(ofs, ofs + size), offset);
    else for (let j = 0; j < h; j++) this.cpu.set(src.subarray(ofs + j * bytes, ofs + (j + 1) * bytes), offset + j * row);
    this.list.push({ texture, level, x, y, w, h, offset, row });
    this.used = up(offset + size, START);
  }

  private now(): void {
    const s = Math.floor(performance.now() / 1000);
    for (let k = Math.max(this.second + 1, s - 7); k <= s; k++) this.seconds[k % 8] = 0;
    this.second = s;
  }
  /** for an error report: how many pictures went to the card in the last seconds, all and the busiest one */
  recent(): string { this.now(); return `${this.seconds.reduce((a, b) => a + b, 0)} in 8 s, most ${Math.max(...this.seconds)}`; }

  /** what has been written goes to the queue: before the draws that need it, and before its texture is destroyed */
  flush(): void {
    const { device, list } = this;
    if (!list.length) return;
    if (!this.buf || this.buf.size < this.used) {
      this.buf?.destroy();
      this.buf = device.createBuffer({ size: up(this.used, 1 << 20), usage: GPUBufferUsage.COPY_SRC | GPUBufferUsage.COPY_DST });
    }
    device.queue.writeBuffer(this.buf, 0, this.cpu, 0, this.used);
    const enc = device.createCommandEncoder();
    for (const c of list)
      enc.copyBufferToTexture({ buffer: this.buf, offset: c.offset, bytesPerRow: c.row, rowsPerImage: c.h }, { texture: c.texture, mipLevel: c.level, origin: [c.x, c.y] }, [c.w, c.h]);
    device.queue.submit([enc.finish()]);
    this.now(); this.seconds[this.second % 8] += list.length;
    this.list = []; this.used = 0;
  }
}
