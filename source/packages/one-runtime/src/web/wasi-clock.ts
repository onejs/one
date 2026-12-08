export function wasiClockTime(view: DataView, clock: number, result: number): number {
  const now = clock === 0 ? Date.now() : clock === 1 ? performance.now() : undefined
  if (now === undefined) return 58
  view.setBigUint64(result, BigInt(Math.floor(now * 1000000)), true)
  return 0
}
