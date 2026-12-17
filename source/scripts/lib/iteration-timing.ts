import { appendFileSync } from 'node:fs'

export const ITERATION_WALL_BUDGET_MS = 20 * 60_000
export const ITERATION_QUEUE_BUDGET_MS = 5 * 60_000

export function reportIterationTiming(
  step: string,
  wallMs: number,
  options: { queueMs?: number; exit?: number; summary?: boolean } = {},
): void {
  const { queueMs, exit, summary } = options
  const over = [
    wallMs > ITERATION_WALL_BUDGET_MS && 'wall over 20m',
    queueMs !== undefined && queueMs > ITERATION_QUEUE_BUDGET_MS && 'queue over 5m',
  ]
    .filter(Boolean)
    .join(', ')
  const text = `[iteration] ${step} wall ${Math.round(wallMs)}ms${queueMs === undefined ? '' : `, queue ${Math.round(queueMs)}ms`}${exit === undefined ? '' : `, exit ${exit}`}${over ? ` (${over})` : ''}`
  if (over && process.env.GITHUB_ACTIONS === 'true') console.error(`::warning::${text}`)
  else console.error(text)
  if ((summary || over) && process.env.GITHUB_STEP_SUMMARY) {
    try {
      appendFileSync(process.env.GITHUB_STEP_SUMMARY, `\n- ${text}\n`)
    } catch (error) {
      console.error(`[iteration] could not write job summary: ${String(error)}`)
    }
  }
}

export function reportIterationWall(step: string, summary = false): void {
  const started = performance.now()
  process.once('exit', (code) => {
    reportIterationTiming(step, performance.now() - started, { exit: code, summary })
  })
}
