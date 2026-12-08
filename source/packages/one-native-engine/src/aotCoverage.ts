const count = (value: unknown) =>
  typeof value === 'number' && Number.isSafeInteger(value) && value >= 0 ? value : null

// bun counts the app's own calls and its packages' calls separately; a release reports both
function readCalls(summary: object, key: string) {
  const calls: unknown = Reflect.get(summary, key)
  if (!calls || typeof calls !== 'object') return null
  const unknown = count(Reflect.get(calls, 'unknown'))
  const guarded = count(Reflect.get(calls, 'guarded'))
  const proven = count(Reflect.get(calls, 'proven'))
  return unknown === null || guarded === null || proven === null
    ? null
    : { unknown, guarded, proven }
}

export function readAotCoverage(report: string) {
  for (const line of report.split('\n')) {
    if (!line.trimStart().startsWith('{"accesses":')) continue
    const summary: unknown = JSON.parse(line)
    if (!summary || typeof summary !== 'object') continue
    const program = readCalls(summary, 'calls')
    const dependencies = readCalls(summary, 'dependencyCalls')
    if (!program || !dependencies) continue
    const unknown = program.unknown + dependencies.unknown
    const guarded = program.guarded + dependencies.guarded
    const proven = program.proven + dependencies.proven
    const total = unknown + guarded + proven
    return {
      calls: { unknown, guarded, proven, total },
      provenCallPercent: total ? (100 * proven) / total : null,
    }
  }
  throw new Error('Bun --explain=json did not report AoT call coverage')
}

export function formatAotCoverage({
  calls,
  provenCallPercent,
}: ReturnType<typeof readAotCoverage>) {
  return provenCallPercent === null
    ? 'AoT call coverage unavailable (no call sites reported)'
    : `AoT call coverage ${provenCallPercent.toFixed(1)}% proven (${calls.proven}/${calls.total}, ${calls.guarded} guarded)`
}
