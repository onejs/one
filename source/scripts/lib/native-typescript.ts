import { readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { availableParallelism } from 'node:os'
import { heavyAdmission } from './heavy-admission'
import type { API, APIOptions } from 'typescript/async'

let cachedLinuxCgroupCpuLimit: number | null | undefined

function linuxCgroupCpuLimit(): number | null {
  if (cachedLinuxCgroupCpuLimit !== undefined) return cachedLinuxCgroupCpuLimit
  if (process.platform !== 'linux') {
    cachedLinuxCgroupCpuLimit = null
    return null
  }
  try {
    const [quotaRaw, periodRaw] = readFileSync('/sys/fs/cgroup/cpu.max', 'utf8')
      .trim()
      .split(/\s+/)
    const quota = Number(quotaRaw)
    const period = Number(periodRaw)
    cachedLinuxCgroupCpuLimit =
      Number.isFinite(quota) && quota > 0 && Number.isFinite(period) && period > 0
        ? Math.max(1, Math.floor(quota / period))
        : null
  } catch {
    cachedLinuxCgroupCpuLimit = null
  }
  return cachedLinuxCgroupCpuLimit
}

function effectiveParallelism(): number {
  const limit = linuxCgroupCpuLimit()
  return limit === null ? availableParallelism() : Math.min(availableParallelism(), limit)
}

export function compilerBudget(): number {
  const admission = heavyAdmission()
  if (admission) {
    return (
      admission.cores ??
      (admission.kind === 'quiet' || process.platform === 'linux'
        ? effectiveParallelism()
        : 1)
    )
  }
  if (process.env.CI === 'true') return effectiveParallelism()
  // linux remote shells already run under an explicit cgroup cpu.max quota on
  // dedicated build hosts; keep unadmitted mac runs conservative at 1 core.
  if (process.platform === 'linux') return Math.min(8, effectiveParallelism())
  return 1
}

export function compilerCores(limit = 4): number {
  return Math.min(limit, compilerBudget())
}

const requireFromHere = createRequire(import.meta.url)

export function createCompilerAPI(options: APIOptions, limit = 4): API {
  // the native api child inherits its scheduler limit when it spawns.
  process.env.GOMAXPROCS = String(compilerCores(limit))
  const tsAsync: typeof import('typescript/async') = requireFromHere('typescript/async')
  return new tsAsync.API(options)
}
