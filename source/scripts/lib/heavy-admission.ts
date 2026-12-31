import { spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { fstatSync, realpathSync } from 'node:fs'
import { availableParallelism, cpus } from 'node:os'
import { resolve } from 'node:path'
import { isMainThread } from 'node:worker_threads'
import { LINUX_CORES_PER_BROWSER } from '../../packages/one-native-engine/src/chromium-admission'
import { terminateProcessGroup } from '../../packages/one-native-engine/src/process-group'
import {
  nativeWindowAdmission,
  teamMachineInstalled,
  windowAdmission,
  type WindowAdmission,
} from '../../packages/peachsim/src/admitted-mac-build'
import { isRecord } from '../../src/helpers/objectGuards'
import { factoryWavePreparationHeld } from './factory-wave-slots'
export { teamMachineInstalled, windowAdmission, type WindowAdmission }
export type HeavyAdmission = WindowAdmission

// linux build scopes own admission even without an explicit cpu quota.
// their command lifetime does not require a native window registry.
const linuxBuildScopeAdmitted = () =>
  process.platform === 'linux' &&
  Boolean(process.env.LINUX_BUILD_SCOPE) &&
  process.env.TM_EXEC_ADMITTED === '1'

// bridge remaining build-scope senders, but never cache a grant after release.
export function heavyAdmission(): HeavyAdmission | null {
  if (linuxBuildScopeAdmitted()) {
    const cores = Number(process.env.TM_EXEC_CPU_CORES)
    return {
      kind: 'heavy',
      cores: Number.isFinite(cores) && cores > 0 ? Math.max(1, Math.floor(cores)) : null,
      scopes: [],
    }
  }
  const admission = windowAdmission()
  if (admission) return admission
  if (process.env.CONTRAST_HEAVY_ADMITTED !== '1') return null
  const cores = Number(process.env.CONTRAST_HEAVY_CPU_CORES)
  return {
    kind: process.env.CONTRAST_HEAVY_ADMISSION_MODE === 'exclusive' ? 'quiet' : 'heavy',
    cores: Number.isFinite(cores) && cores > 0 ? Math.max(1, Math.floor(cores)) : null,
    scopes: [],
  }
}

// preserve the project's existing eighth-of-host reservation, rounded upward
// because native windows reserve whole cores.
// availableParallelism() reflects a caller shell's cgroup quota on Linux (often 1 or 8);
// size new heavy-window requests against the host's real logical core count.
function hostLogicalCpus(): number {
  return Math.max(availableParallelism(), cpus().length)
}

export function defaultHeavyCores(): number {
  const ratio = Number(process.env.CONTRAST_HEAVY_CPU_PER_JOB ?? '0.125')
  const cores = Math.ceil(hostLogicalCpus() * ratio)
  if (!Number.isFinite(cores) || cores < 1 || cores > 4294967295)
    throw new Error('invalid project core reservation')
  return cores
}

// swift and native builds reject a 1-core grant (assertSwiftBuildCores) and
// need multi-core parallelism without saturating shared hosts. interactive Macs
// (<= 16 cores) enforce a 30% CPU idle floor, so requesting half the host
// starves in the heavy queue whenever agents use >20% CPU.
export function nativeBuildHeavyCores(): number {
  const host = hostLogicalCpus()
  if (process.platform === 'linux' && host >= 64) {
    return Math.min(16, Math.max(8, defaultHeavyCores()))
  }
  if (process.platform === 'darwin') {
    const cap = host <= 16 ? 4 : 6
    return Math.min(cap, Math.max(2, Math.floor(host / 3), defaultHeavyCores()))
  }
  return Math.min(8, Math.max(2, Math.floor(host / 2), defaultHeavyCores()))
}

export function repositoryInterlockScope(
  group: 'wave' | 'validation',
  repository: string,
): string {
  const result = spawnSync('git', ['-C', repository, 'rev-parse', '--show-toplevel'], {
    encoding: 'utf8',
  })
  if (result.error) throw result.error
  if (result.status !== 0)
    throw new Error(`cannot resolve repository interlock: ${repository}`)
  // assets belong to the physical checkout, not the common git directory.
  const checkout = realpathSync(result.stdout.trim())
  return `contrast-preview-${createHash('sha256').update(checkout).digest('hex')}=${group}`
}

export function windowOwnsScopes(
  admission: WindowAdmission | null,
  scopes: string[],
): boolean {
  return (
    admission?.kind === 'heavy' &&
    scopes.every((scope) => {
      const resource = scope.split('=', 1)[0]!
      return admission.scopes.includes(scope) || admission.scopes.includes(resource)
    })
  )
}

export function releaseHeavyWindow(): void {
  const released = spawnSync('tm', ['machine', 'grant', 'release'], {
    stdio: ['ignore', 'ignore', 'inherit'],
  })
  if (released.error) throw released.error
  if (released.status !== 0)
    throw new Error(`tm machine grant release exited ${released.status}`)
}

export function releaseHeavyWindowIfHeld() {
  const grant = nativeWindowAdmission()
  if (grant?.kind !== 'heavy') return
  releaseHeavyWindow()
  return grant
}

// re-enter the same local window after yielding to a producer or release.
export function resumeHeavyCommand(
  cores: number,
  priority: number,
  memoryMiB?: number,
  args = process.argv.slice(1),
  cwd?: string,
  env = process.env,
  admissionTimeout?: string,
) {
  const next = spawnSync(
    'tm',
    [
      'run',
      '--window',
      'heavy',
      '--here',
      '--cores',
      String(cores),
      '--wait',
      ...(admissionTimeout ? ['--wait-timeout', admissionTimeout] : []),
      '--param',
      `priority=${priority}`,
      ...(memoryMiB ? ['--param', `memory_mib=${memoryMiB}`] : []),
      '--',
      process.execPath,
      ...process.execArgv,
      ...args,
    ],
    { cwd, env, stdio: 'inherit' },
  )
  if (next.error) throw next.error
  return next.status ?? 1
}

// a window taken by a wider script still covers what that script runs next.
export function releaseOwnWindow(kind: 'heavy' | 'quiet'): void {
  const admission = nativeWindowAdmission()
  if (admission?.kind === kind && admission.own) releaseHeavyWindow()
}

export function releaseOwnedHeavyCoreGrant(scriptFile: string): boolean {
  if (process.env.PEACH_HEAVY_GRANT_REEXEC !== scriptFile) return false
  delete process.env.PEACH_HEAVY_GRANT_REEXEC
  releaseHeavyWindowIfHeld()
  return true
}

function boundedHeavyCores(requestedCores: number): number {
  const host = hostLogicalCpus()
  const maxCores =
    process.platform === 'darwin' ? nativeBuildHeavyCores() : Math.max(1, host - 2)
  return Math.max(1, Math.min(Math.floor(requestedCores), maxCores))
}

// explicit memory reservation matching runner-status.sh so heavy windows never
// take an unsized grant that reserves a builder's entire heavy memory budget.
function defaultHeavyMemoryMib(cores: number): number {
  return Math.max(4096, Math.min(49152, Math.floor(cores) * 1536))
}

export function heavyCommand(
  command: string[],
  cores = defaultHeavyCores(),
  memoryMib?: number,
): [string, string[]] {
  if (process.env.CI === 'true' || heavyAdmission() || !teamMachineInstalled()) {
    return [command[0]!, command.slice(1)]
  }
  const bounded = boundedHeavyCores(cores)
  const mem =
    memoryMib && Number.isFinite(memoryMib) && memoryMib > 0
      ? Math.floor(memoryMib)
      : defaultHeavyMemoryMib(bounded)
  return [
    'tm',
    [
      'run',
      '--window',
      'heavy',
      '--wait',
      '--cores',
      String(bounded),
      '--param',
      `memory_mib=${mem}`,
      '--',
      ...command,
    ],
  ]
}

// wraps a local CPU-bound child command in a heavy-window grant on this host
// only when this process does not already hold an adequate core grant.
export function localHeavyCommand(
  command: string[],
  requestedCores = defaultHeavyCores(),
  memoryMib?: number,
): [string, string[]] {
  const cores = boundedHeavyCores(requestedCores)
  const granted =
    heavyAdmission()?.cores ??
    (linuxBuildScopeAdmitted() ? windowAdmission()?.cores : null)
  if (
    (granted != null && (granted > 1 || cores <= 1)) ||
    process.env.CI === 'true' ||
    !teamMachineInstalled()
  ) {
    return [command[0]!, command.slice(1)]
  }
  const mem =
    memoryMib && Number.isFinite(memoryMib) && memoryMib > 0
      ? Math.floor(memoryMib)
      : defaultHeavyMemoryMib(cores)
  return [
    'tm',
    [
      'run',
      '--window',
      'heavy',
      '--here',
      '--wait',
      '--cores',
      String(cores),
      '--param',
      `memory_mib=${mem}`,
      '--',
      ...command,
    ],
  ]
}

export function hostQuietLendingMaxSeconds(): number | undefined {
  if (!teamMachineInstalled()) return undefined
  const policy = spawnSync('tm', ['machine', 'policy', '--json'], {
    encoding: 'utf8',
    timeout: 5000,
  })
  if (policy.status !== 0 || !policy.stdout) return undefined
  try {
    const parsed: unknown = JSON.parse(policy.stdout)
    const lending = isRecord(parsed) ? parsed.quiet_lending : undefined
    const maxMs = isRecord(lending) ? lending.max_ms : undefined
    if (typeof maxMs === 'number' && Number.isFinite(maxMs) && maxMs > 0) {
      return Math.max(1, Math.floor(maxMs / 1000))
    }
  } catch {
    return undefined
  }
  return undefined
}

// ensures fan-out proof commands hold an explicit heavy-window core grant on
// both Linux and macOS (including Linux build scopes where heavyAdmission() is
// non-null with cores: null). returns the granted core count, or null in CI or
// environments without Team Machine.
export function ensureHeavyCoreGrant(
  requestedCores: number,
  scriptFile: string,
  args: readonly string[],
  options?: { memoryMib?: number; maxDuration?: string; priority?: number },
): number | null {
  const cores = boundedHeavyCores(requestedCores)
  const granted =
    heavyAdmission()?.cores ??
    (linuxBuildScopeAdmitted() ? windowAdmission()?.cores : null)
  if (granted != null && (granted > 1 || cores <= 1)) return granted
  if (process.env.PEACH_HEAVY_GRANT_REEXEC === scriptFile) {
    if (granted != null) return granted
    throw new Error('Team Machine heavy window has no core grant')
  }
  if (process.env.CI === 'true' || !teamMachineInstalled()) return null
  // bun has already applied --cwd to the directory the child inherits.
  const runtimeArgs = process.execArgv.filter(
    (arg, index, args) =>
      arg !== '--cwd' && !arg.startsWith('--cwd=') && args[index - 1] !== '--cwd',
  )
  const tmArgs = [
    'run',
    '--window',
    'heavy',
    '--here',
    '--wait',
    '--cores',
    String(cores),
  ]
  if (options?.memoryMib && Number.isFinite(options.memoryMib) && options.memoryMib > 0) {
    tmArgs.push('--param', `memory_mib=${Math.floor(options.memoryMib)}`)
  }
  if (options?.maxDuration) {
    tmArgs.push('--max', options.maxDuration)
  }
  if (options?.priority !== undefined)
    tmArgs.push('--param', `priority=${options.priority}`)
  tmArgs.push('--', process.execPath, ...runtimeArgs, scriptFile, ...args)
  // stdio: 'inherit' inside a Worker writes to the parent process's OS fds,
  // bypassing worker.stdout/stderr and dropping all child output.
  const admitted = spawnSync('tm', tmArgs, {
    stdio: isMainThread ? 'inherit' : ['ignore', 'pipe', 'pipe'],
    ...(isMainThread ? {} : { maxBuffer: 64 * 1024 * 1024 }),
    env: { ...process.env, PEACH_HEAVY_GRANT_REEXEC: scriptFile },
  })
  if (!isMainThread) {
    if (admitted.stdout?.length) process.stdout.write(admitted.stdout)
    if (admitted.stderr?.length) process.stderr.write(admitted.stderr)
  }
  if (admitted.error) throw admitted.error
  process.exit(admitted.status ?? 1)
}

export function admitBrowserJobs(
  requested: number,
  scriptFile: string,
  perBrowser = process.platform === 'linux' ? LINUX_CORES_PER_BROWSER : 1,
): number {
  const cores = ensureHeavyCoreGrant(
    requested * perBrowser,
    scriptFile,
    process.argv.slice(2),
    { memoryMib: Math.max(4096, Math.min(49152, Math.floor(requested) * 3072)) },
  )
  return cores === null
    ? requested
    : Math.max(1, Math.min(requested, Math.floor(cores / perBrowser)))
}

// successor is only for a caller that has joined all work sharing its heavy
// grant. ordinary nested measurements must let the native gate refuse them.
export function quietCommand(
  command: string[],
  repository: string,
  successor = false,
  admissionTimeout?: string,
): string[] {
  return [
    'tm',
    'run',
    '--window',
    'quiet',
    '--max',
    '10m',
    ...(admissionTimeout ? ['--wait-timeout', admissionTimeout] : []),
    ...(successor && windowAdmission()?.kind === 'heavy'
      ? ['--param', 'successor=true']
      : []),
    '--',
    process.execPath,
    import.meta.filename,
    'run',
    'default',
    repository,
    '--',
    'bash',
    resolve(import.meta.dirname, '../heavy.sh'),
    '--exclusive',
    '--',
    ...command,
  ]
}

async function runAdmittedCommand(
  qos: string,
  repository: string,
  argv: string[],
): Promise<number> {
  if (qos !== 'utility' && qos !== 'default' && qos !== 'service')
    throw new Error('unknown command QoS')
  if (!argv.length) throw new Error('empty admitted command')
  const admission = windowAdmission()
  if (!admission) throw new Error('command needs verified native admission')
  const preparePort = Number(process.env.CONTRAST_STACK_PREPARE_PORT ?? '0')
  if (await factoryWavePreparationHeld(preparePort)) {
    console.error(`stack slot is held by factory preparation (port ${preparePort})`)
    return 75
  }
  const env = { ...process.env }
  // admission-only metadata must not reach children: the build stamp records every CONTRAST_ key.
  delete env.CONTRAST_STACK_PREPARE_PORT
  // quiet cannot phase-release. keep the existing exclusive protocol only
  // within its verified quiet ancestor so nested legacy interlocks can reuse it.
  if (admission.kind !== 'quiet' || env.CONTRAST_HEAVY_ADMISSION_MODE !== 'exclusive') {
    delete env.CONTRAST_HEAVY_RELEASE_FILE
    delete env.CONTRAST_HEAVY_ADMITTED
    delete env.CONTRAST_HEAVY_ADMISSION_MODE
  }
  delete env.CONTRAST_HEAVY_CPU_CORES
  if (admission.cores) env.CONTRAST_HEAVY_CPU_CORES = String(admission.cores)
  if (process.platform === 'darwin') {
    argv = [
      'bash',
      resolve(import.meta.dirname, 'cocoapods-cache.sh'),
      repository,
      '--',
      ...argv,
    ]
    // command QoS also works when the native window reuses an ancestor grant.
    if (qos === 'utility') argv = ['taskpolicy', '-c', 'utility', ...argv]
  }
  const rampSeconds = Number(process.env.CONTRAST_HEAVY_RAMP_SECONDS ?? '30')
  if (
    qos === 'service' &&
    (!Number.isFinite(rampSeconds) || rampSeconds <= 0 || rampSeconds > 2147483)
  )
    throw new Error('invalid service startup ramp')
  const result = await runChild(
    argv,
    env,
    qos === 'service' ? rampSeconds * 1000 : undefined,
  )
  if (admission.kind === 'quiet') {
    // the native wrapper retains its grant while untagged capture owners drain.
    const fence = await runChild(
      ['python3', resolve(import.meta.dirname, 'heavy-capture-release.py')],
      env,
    )
    if (fence.signal) process.kill(process.pid, fence.signal)
    if (fence.code !== 0) return fence.code
  }
  if (result.signal) process.kill(process.pid, result.signal)
  return result.code
}

function descriptorOpen(fd: number) {
  try {
    fstatSync(fd)
    return true
  } catch {
    return false
  }
}

async function runChild(argv: string[], env: NodeJS.ProcessEnv, releaseAfterMs?: number) {
  return new Promise<{ code: number; signal: NodeJS.Signals | null }>((done, reject) => {
    // a build slot admitted by the dispatcher is an open descriptor named in
    // the environment; a spawn passes only stdio, so name it here too.
    const slotFd = Number(env.REMOTE_BUILD_SLOT_FD)
    const stdio: Array<'inherit'> = ['inherit', 'inherit', 'inherit']
    if (Number.isInteger(slotFd) && slotFd > 2 && descriptorOpen(slotFd))
      stdio[slotFd] = 'inherit'
    // remote preparation keeps the base handshake separate from admission logs.
    if (env.REMOTE_MAC_HANDSHAKE_FD !== undefined) {
      if (env.REMOTE_MAC_HANDSHAKE_FD !== '6' || !descriptorOpen(6))
        throw new Error('invalid remote Mac handshake descriptor')
      stdio[6] = 'inherit'
    }
    const child = spawn(argv[0]!, argv.slice(1), { stdio, env })
    const signals = ['SIGINT', 'SIGTERM', 'SIGHUP'] as const
    const handlers = signals.map((signal) => () => child.kill(signal))
    signals.forEach((signal, index) => process.on(signal, handlers[index]!))
    const releaseTimer =
      releaseAfterMs === undefined
        ? undefined
        : setTimeout(async () => {
            try {
              releaseHeavyWindow()
            } catch (error) {
              const stopError = await terminateProcessGroup(child, 'SIGTERM').then(
                () => undefined,
                (stop: unknown) => stop,
              )
              cleanup()
              const message = error instanceof Error ? error.message : String(error)
              reject(
                stopError
                  ? new Error(`${message}; ${String(stopError)}`)
                  : error instanceof Error
                    ? error
                    : new Error(message),
              )
            }
          }, releaseAfterMs)
    const cleanup = () => {
      clearTimeout(releaseTimer)
      signals.forEach((signal, index) => process.off(signal, handlers[index]!))
    }
    child.once('error', (error) => {
      cleanup()
      reject(error instanceof Error ? error : new Error(String(error)))
    })
    child.once('exit', (code, signal) => {
      cleanup()
      done({ code: code ?? 1, signal })
    })
  })
}

if (import.meta.main) {
  const [operation, first, repository, separator, ...argv] = process.argv.slice(2)
  try {
    if (operation === 'kind' && !first) {
      console.log(windowAdmission()?.kind ?? 'none')
    } else if (operation === 'build-cores' && first && !repository) {
      const requested = Number(first)
      if (!Number.isSafeInteger(requested) || requested < 1)
        throw new Error('build cores must be a positive integer')
      console.log(Math.min(requested, windowAdmission()?.cores ?? availableParallelism()))
    } else if (operation === 'cores' && !first) {
      console.log(defaultHeavyCores())
    } else if (
      operation === 'scope' &&
      (first === 'wave' || first === 'validation') &&
      repository &&
      !separator
    ) {
      console.log(repositoryInterlockScope(first, repository))
    } else if (operation === 'quiet') {
      const args = process.argv.slice(3)
      const successor = args[0] === '--successor'
      if (successor) args.shift()
      const admissionTimeout = args[0] === '--timeout' ? args[1] : undefined
      if (admissionTimeout) args.splice(0, 2)
      const root = args.shift()
      if (!root || args.shift() !== '--' || !args.length)
        throw new Error('quiet needs REPOSITORY -- COMMAND')
      const result = await runChild(
        quietCommand(args, root, successor, admissionTimeout),
        process.env,
      )
      if (result.signal) process.kill(process.pid, result.signal)
      process.exitCode = result.code
    } else if (operation === 'run' && first && repository && separator === '--') {
      process.exitCode = await runAdmittedCommand(first, repository, argv)
    } else {
      throw new Error(
        'expected scope wave|validation REPOSITORY or run utility|default REPOSITORY -- COMMAND',
      )
    }
  } catch (error) {
    console.error(error instanceof Error ? error.message : String(error))
    process.exitCode = 1
  }
}
