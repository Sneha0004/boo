export const NAME = /^[a-z0-9_-]{1,32}$/
const FRAME_WIDTH = 56, SHEET_HEIGHT = 128, MAX_FRAMES = 120

/** Checks a PNG strip of 56x64 frames: the ghost on the top row, its shadow below. */
export function checkStrip(png: ArrayBuffer, times: string): { ms: number[] } | { error: string } {
  const view = new DataView(png)
  // The 8 signature bytes, then the IHDR chunk, which starts with the width and height.
  if (png.byteLength < 33 || view.getUint32(0) !== 0x89504e47 || view.getUint32(4) !== 0x0d0a1a0a
    || view.getUint32(12) !== 0x49484452) return { error: 'not a PNG' }
  const width = view.getUint32(16), height = view.getUint32(20)
  if (height !== SHEET_HEIGHT || width === 0 || width % FRAME_WIDTH !== 0) {
    return { error: `the strip is ${width}x${height}; it must be 128 high and a multiple of 56 wide` }
  }
  const frames = width / FRAME_WIDTH
  if (frames > MAX_FRAMES) return { error: `${frames} frames; the most is ${MAX_FRAMES}` }
  const ms = times.split(',').map(Number)
  if (ms.length !== frames || ms.some((t) => !Number.isInteger(t) || t < 20 || t > 10_000)) {
    return { error: `ms needs ${frames} comma-separated whole numbers from 20 to 10000, one per frame` }
  }
  return { ms }
}
