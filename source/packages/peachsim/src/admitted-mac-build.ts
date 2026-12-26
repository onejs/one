import { availableParallelism } from 'node:os'
import { runTeamMachine } from './team-machine'

export type WindowAdmission =
  // own: the window was taken for this process alone, not for a script around it
  | {
      kind: 'heavy' | 'quiet'
      cores: number | null
      priority?: number
      memoryMiB?: number
      scopes: string[]
      own?: boolean
    }
  | { kind: 'external'; name: string; cores: null }
let cachedTeamMachineInstalled: boolean | undefined

// a host without tm (a stranger's machine, a disposable guest, or an isolated
// HOME without ~/.team-machine) has no window registry, so its heavy work runs
// unadmitted.
export function teamMachineInstalled(): boolean {
  // a parent that holds the admission (the runtime release's scratch home has no team machine
  // state for tm to read) leaves nothing for tm to place.
  if (process.env.CONTRAST_HEAVY_ADMITTED === '1') return false
  if (cachedTeamMachineInstalled !== undefined) return cachedTeamMachineInstalled
  const result = runTeamMachine(['--version'], { stdio: 'ignore' })
  cachedTeamMachineInstalled =
    result !== undefined && !result.error && result.status === 0
  return cachedTeamMachineInstalled
}

// do not cache authority: release returns capacity while this process stays live.
export function windowAdmission(): WindowAdmission | null {
  if (process.env.CONTRAST_HEAVY_ADMITTED === '1') {
    const cores = Number(process.env.CONTRAST_HEAVY_CPU_CORES)
    return {
      kind: process.env.CONTRAST_HEAVY_ADMISSION_MODE === 'exclusive' ? 'quiet' : 'heavy',
      cores: Number.isFinite(cores) && cores > 0 ? Math.max(1, Math.floor(cores)) : null,
      scopes: [],
    }
  }
  return nativeWindowAdmission()
}

export function nativeWindowAdmission(): WindowAdmission | null {
  const result = runTeamMachine(['machine', 'grant', 'show', '--json'], {
    stdio: ['ignore', 'pipe', 'inherit'],
  })
  if (!result) return null
  // a host without tm (a disposable guest) has no window registry to admit it
  if (result.error && 'code' in result.error && result.error.code === 'ENOENT')
    return null
  if (result.error) throw result.error
  if (result.status === 1) return null
  if (result.status !== 0)
    throw new Error(`tm machine grant show exited ${result.status}`)
  const entry = JSON.parse(result.stdout) as {
    kind: string
    name?: string
    cores?: number
    priority?: number
    memory_mib?: number
    scopes?: string[]
    pgid?: number
  }
  if (entry.kind === 'external')
    return { kind: 'external', name: entry.name ?? '', cores: null }
  if (entry.kind !== 'heavy' && entry.kind !== 'quiet')
    throw new Error(`tm machine grant show returned kind ${entry.kind}`)
  return {
    kind: entry.kind,
    cores: entry.cores && entry.cores > 0 ? entry.cores : null,
    priority: Number.isSafeInteger(entry.priority) ? entry.priority : undefined,
    memoryMiB: Number.isSafeInteger(entry.memory_mib) ? entry.memory_mib : undefined,
    scopes: entry.scopes ?? [],
    own: entry.pgid === process.pid,
  }
}

// a held destination slot and verified native grant authorize local compilation.
export function admittedMacBuilderSlot(
  env: { readonly [key: string]: string | undefined } = process.env,
): boolean {
  if (process.platform !== 'darwin' || env.REMOTE_MAC_SLOT_HELD !== '1') return false
  return windowAdmission() !== null
}

// core count granted by the active window or agent-shell budget, capped by host parallelism.
// unadmitted runs on shared fleet machines throttle to a safe slice (matching swiftBuildJobs)
// so stacking local builds do not oversubscribe the host, while admitted and non-fleet runs keep full speed.
export function admittedCores(fallbackCap = 16): number {
  const admission = windowAdmission()
  const host = Math.max(1, availableParallelism())
  if (admission) {
    if (Number.isInteger(admission.cores) && admission.cores! > 0)
      return Math.min(admission.cores!, host)
    return Math.min(fallbackCap, host)
  }
  const granted = Number(process.env.TM_EXEC_CPU_CORES)
  if (Number.isInteger(granted) && granted > 0) return Math.min(granted, host)
  if (teamMachineInstalled()) {
    return Math.min(fallbackCap, 4, Math.max(1, Math.floor(host / 4)))
  }
  return Math.min(fallbackCap, host)
}

// cap unadmitted/unsized Binaryen runs at 8 threads instead of availableParallelism()
// (up to 128 on beast2 / 18 on Macs), where extra threads bloat arena RSS without
// speeding up passes. explicit --cores grants and BINARYEN_CORES still apply.
export function binaryenJobs(cores = admittedCores(8)): number {
  const requested = Number(process.env.BINARYEN_CORES)
  return Number.isInteger(requested) && requested > 0 ? Math.min(cores, requested) : cores
}
