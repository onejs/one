const count = (value: unknown) =>
  typeof value === 'number' && Number.isSafeInteger(value) && value >= 0 ? value : null

function readCalls(calls: unknown) {
  if (!calls || typeof calls !== 'object') return null
  if (!('unknown' in calls && 'guarded' in calls && 'proven' in calls)) return null
  const unknown = count(calls.unknown)
  const guarded = count(calls.guarded)
  const proven = count(calls.proven)
  return unknown === null || guarded === null || proven === null
    ? null
    : { unknown, guarded, proven }
}

export function readAotCoverage(report: string) {
  for (const line of report.split('\n')) {
    if (!line.trimStart().startsWith('{"accesses":')) continue
    const summary: unknown = JSON.parse(line)
    if (!summary || typeof summary !== 'object' || !('calls' in summary)) continue
    const calls = readCalls(summary.calls)
    if (!calls) continue
    // desktop bun reports one set of counts; newer compilers split out package calls
    if ('dependencyCalls' in summary) {
      const dependencies = readCalls(summary.dependencyCalls)
      if (!dependencies) continue
      calls.unknown += dependencies.unknown
      calls.guarded += dependencies.guarded
      calls.proven += dependencies.proven
    }
    const total = calls.unknown + calls.guarded + calls.proven
    return {
      calls: { ...calls, total },
      provenCallPercent: total ? (100 * calls.proven) / total : null,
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
