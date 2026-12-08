import type { PerformanceResult } from './types'

export function framePerformance(
  intervals: readonly number[],
  refreshMs: number,
  cpuMs: number,
  elapsedMs: number,
): PerformanceResult {
  const sorted = intervals
    .filter((value) => value > 0 && Number.isFinite(value))
    .sort((a, b) => a - b)
  if (!sorted.length || !(refreshMs > 0) || !(elapsedMs > 0))
    throw new Error('No frame timing samples were recorded')
  const over = sorted.filter((value) => value > refreshMs * 1.1).length
  return {
    fps: (1000 * sorted.length) / sorted.reduce((sum, value) => sum + value, 0),
    p95FrameMs: sorted[Math.ceil(sorted.length * 0.95) - 1],
    overRefreshPct: (100 * over) / sorted.length,
    cpuPct: (100 * Math.max(0, cpuMs)) / elapsedMs,
    frames: sorted.length,
    refreshMs,
  }
}
