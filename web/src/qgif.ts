// QGIF faces: 128x64, one bit per pixel, 0 = lit.

export interface Face {
  frameCount: number;
  width: number;
  height: number;
  delays: number[];
  frames: Uint8Array[];
  bytes: ArrayBuffer;
}

export function parseQgif(bytes: ArrayBuffer): Face {
  const view = new DataView(bytes);
  const frameCount = view.getUint8(0);
  const width = view.getUint16(1, true);
  const height = view.getUint16(3, true);
  if (frameCount === 0 || width !== 128 || height !== 64) throw new Error('not a 128x64 .qgif face');

  const delays: number[] = [];
  for (let i = 0; i < frameCount; i++) delays.push(view.getUint16(5 + i * 2, true));

  const frameSize = (width * height) / 8;
  const start = 5 + frameCount * 2;
  if (bytes.byteLength < start + frameCount * frameSize) throw new Error('the file is cut short');
  const frames: Uint8Array[] = [];
  for (let i = 0; i < frameCount; i++) frames.push(new Uint8Array(bytes, start + i * frameSize, frameSize));
  return { frameCount, width, height, delays, frames, bytes };
}

export function drawFrame(ctx: CanvasRenderingContext2D, face: Face, index: number): void {
  const { width, height } = face;
  const frame = face.frames[index % face.frameCount];
  const image = ctx.createImageData(width, height);
  for (let i = 0; i < width * height; i++) {
    const lit = ((frame[i >> 3] >> (7 - (i & 7))) & 1) === 0 ? 255 : 0;
    image.data[i * 4] = image.data[i * 4 + 1] = image.data[i * 4 + 2] = lit;
    image.data[i * 4 + 3] = 255;
  }
  ctx.putImageData(image, 0, 0);
}

// Faces already fetched or uploaded, by filename.
const cache = new Map<string, Face>();

export function rememberFace(filename: string, face: Face): void {
  cache.set(filename, face);
}

export async function loadFace(filename: string): Promise<Face> {
  const known = cache.get(filename);
  if (known) return known;
  const res = await fetch(`/${filename}`);
  if (!res.ok) throw new Error(`could not load ${filename}`);
  const face = parseQgif(await res.arrayBuffer());
  cache.set(filename, face);
  return face;
}

const still = matchMedia('(prefers-reduced-motion: reduce)');

/** Plays a face on a canvas until the returned function is called. */
export function playFace(canvas: HTMLCanvasElement, face: Face): () => void {
  const ctx = canvas.getContext('2d');
  if (!ctx) return () => undefined;
  let timer = 0;
  let i = 0;
  const next = (): void => {
    drawFrame(ctx, face, i);
    if (still.matches || face.frameCount < 2) return;
    timer = window.setTimeout(next, Math.max(face.delays[i] || 100, 40));
    i = (i + 1) % face.frameCount;
  };
  next();
  return () => clearTimeout(timer);
}

/** The middle frame says more about a face than the first one. */
export function drawThumbnail(canvas: HTMLCanvasElement, face: Face): void {
  const ctx = canvas.getContext('2d');
  if (ctx) drawFrame(ctx, face, Math.floor(face.frameCount / 2));
}
