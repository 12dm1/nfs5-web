// FPS1: what a frame costs the GPU, by the passes' own clocks (WebGPU "timestamp-query", where the browser has it; Chrome rounds
// them to 0.1 ms, the average over many frames stays right). The sum of the passes, not the span from the first to the last one:
// the segments of a frame come as the game thread finishes them and the GPU stands still between them.
export type GpuPart = 'scene' | 'cube' | 'bloom' | 'present';
const PARTS: GpuPart[] = ['scene', 'cube', 'bloom', 'present'];
export type GpuTime = Record<GpuPart, number> & { all: number; n: number };
const PASSES = 48, BUFFERS = 4;

export class GpuTimer {
  private set: GPUQuerySet; private res: GPUBuffer; private free: GPUBuffer[] = [];
  private parts: GpuPart[] = [];
  /** sums since the start */
  private n = 0; private sum: Record<GpuPart, number> = { scene: 0, cube: 0, bloom: 0, present: 0 };
  constructor(private device: GPUDevice) {
    this.set = device.createQuerySet({ type: 'timestamp', count: PASSES * 2 });
    this.res = device.createBuffer({ size: PASSES * 16, usage: GPUBufferUsage.QUERY_RESOLVE | GPUBufferUsage.COPY_SRC });
    for (let i = 0; i < BUFFERS; i++) this.free.push(device.createBuffer({ size: PASSES * 16, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ }));
  }
  /** the timestamps of the next pass (undefined: this frame has too many passes, the rest is not counted) */
  pass(part: GpuPart): GPURenderPassTimestampWrites | undefined {
    const i = this.parts.length;
    if (i >= PASSES) return undefined;
    this.parts.push(part);
    return { querySet: this.set, beginningOfPassWriteIndex: i * 2, endOfPassWriteIndex: i * 2 + 1 };
  }
  /** a frame's last pass is in the encoder; call the result after the submit */
  frame(enc: GPUCommandEncoder): (() => void) | null {
    const parts = this.parts; this.parts = [];
    const b = parts.length ? this.free.pop() : undefined;
    if (!b) return null;                       // every buffer is still on its way: this frame is not counted
    enc.resolveQuerySet(this.set, 0, parts.length * 2, this.res, 0);
    enc.copyBufferToBuffer(this.res, 0, b, 0, parts.length * 16);
    return () => void b.mapAsync(GPUMapMode.READ).then(() => {
      const t = new BigInt64Array(b.getMappedRange());
      let ok = true;
      const ms = parts.map((_, i) => { const d = Number(t[2 * i + 1] - t[2 * i]) / 1e6; if (!(d >= 0 && d < 1000)) ok = false; return d; });
      b.unmap(); this.free.push(b);
      if (!ok) return;                         // the clock was reset (a sleeping GPU)
      this.n++; parts.forEach((p, i) => { this.sum[p] += ms[i]; });
    }, () => { /* the device is gone */ });
  }
  /** a reader of its own: each call gives the average ms a frame since its last one, by part and in all; null: nothing measured */
  reader(): () => GpuTime | null {
    let n0 = this.n, was = { ...this.sum };
    return () => {
      const n = this.n - n0;
      if (!n) return null;
      const r = { all: 0, n } as GpuTime;
      for (const p of PARTS) { r[p] = (this.sum[p] - was[p]) / n; r.all += r[p]; }
      n0 = this.n; was = { ...this.sum };
      return r;
    };
  }
}
