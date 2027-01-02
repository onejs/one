import {
  execFile,
  spawn,
  spawnSync,
  type ChildProcess,
  type ChildProcessWithoutNullStreams,
  type SpawnOptions,
} from 'node:child_process'
import {
  appendFileSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { Duplex } from 'node:stream'
import { setTimeout as sleep } from 'node:timers/promises'
import { readProcessTable } from './process-table.ts'

const GRACEFUL_TIMEOUT_MS = 3_000

// as in one-bundler's hostFiles.ts. CI jobs check this file out without that one
const errorCode = (error: unknown) =>
  typeof error === 'object' && error !== null && 'code' in error ? error.code : undefined
const FORCED_EXIT_TIMEOUT_MS = 1_000
// a killed process still finishes its pending disk writes before it exits, which
// takes many seconds on a builder whose drives are stalled.
const KILLED_EXIT_TIMEOUT_MS = 60_000
// confirming exit scans the whole host table, which a busy builder cannot read in
// the forced-exit window. an unfinished scan would report a gone group as alive.
const EXIT_SCAN_TIMEOUT_MS = 10_000
// a thrashing mac takes seconds to spawn each pgrep, so the frozen walk gets
// the process table's own budget rather than the graceful one.
const INSPECTION_TIMEOUT_MS = 10_000
const FREEZE_GUARD_NAME = 'process-freeze-guard'

export type OwnedProcessOptions = Omit<SpawnOptions, 'detached' | 'shell' | 'stdio'>
export type OwnedProcessOutput = 'pipe' | 'ignore' | 'inherit' | number

const ownedProcessGroups = new WeakSet<ChildProcess>()
// swiftc creates separate groups for its frontends. freeze parents before
// reading their children so they cannot launch or exit during the walk.
const stopCompilerTree = [
  'stop_tree() {',
  '  kill -STOP "$1" 2>/dev/null || return',
  process.platform === 'linux'
    ? [
        'children=',
        'for file in /proc/"$1"/task/*/children; do',
        '  [ -r "$file" ] || continue',
        '  pids=',
        '  IFS= read -r pids <"$file" || :',
        '  children="$children $pids"',
        'done',
      ].join('\n')
    : 'children=$(/usr/bin/pgrep -P "$1")',
  '  for child in $children; do stop_tree "$child"; done',
  '  kill -KILL "$1" 2>/dev/null || :',
  '}',
].join('\n')

export function spawnOwnedProcessGroup(
  command: string,
  args: readonly string[],
  options: OwnedProcessOptions & { output?: undefined },
  register?: (child: ChildProcess) => void,
): ChildProcessWithoutNullStreams
export function spawnOwnedProcessGroup(
  command: string,
  args: readonly string[],
  options: OwnedProcessOptions & { output: [OwnedProcessOutput, OwnedProcessOutput] },
  register?: (child: ChildProcess) => void,
): ChildProcess
export function spawnOwnedProcessGroup(
  command: string,
  args: readonly string[],
  options: OwnedProcessOptions & { output?: [OwnedProcessOutput, OwnedProcessOutput] },
  register?: (child: ChildProcess) => void,
): ChildProcess {
  const { output, ...launch } = options
  // the monitor shares the compiler's uid and group. only the builder owns
  // the writing end, so its death kills the group even after SIGKILL.
  const child = spawn(
    '/bin/sh',
    [
      '-c',
      [
        'IFS= read -r start || exit 1',
        'exec 3<&0',
        '"$@" </dev/null 3<&- &',
        'compiler=$!',
        '(',
        '  trap "" HUP INT TERM',
        '  IFS= read -r _ <&3',
        stopCompilerTree,
        '  stop_tree "$compiler"',
        '  kill -KILL 0',
        ') >/dev/null 2>&1 &',
        'monitor=$!',
        'wait "$compiler"',
        'status=$?',
        'kill -KILL "$monitor" 2>/dev/null',
        'wait "$monitor" 2>/dev/null',
        'exit "$status"',
      ].join('\n'),
      'process-group',
      command,
      ...args,
    ],
    {
      ...launch,
      detached: true,
      stdio: output ? ['pipe', ...output] : ['pipe', 'pipe', 'pipe'],
      windowsHide: true,
    },
  )
  ownedProcessGroups.add(child)
  const control = child.stdin!
  control.on('error', () => {})
  try {
    if (child.pid === undefined) control.destroy()
    else {
      register?.(child)
      control.write('go\n')
    }
  } catch (error) {
    control.destroy()
    throw error
  }
  return child
}

// keep this self-contained: the detached browser host embeds its source.
export function listProcessChildren(parents: number[], timeoutMs = 10_000): number[] {
  if (parents.some((pid) => !Number.isInteger(pid) || pid <= 1))
    throw new Error('process inspection requires valid parent pids')
  if (parents.length === 0) return []
  const exited = (error: unknown) =>
    typeof error === 'object' &&
    error !== null &&
    'code' in error &&
    error.code === 'ENOENT'
  const deadline = Date.now() + timeoutMs
  let children: string
  if (process.platform === 'linux') {
    // pgrep scans unrelated host processes. every thread can own children.
    const lists: string[] = []
    for (const parent of parents) {
      try {
        const tasks = `/proc/${parent}/task`
        for (const thread of readdirSync(tasks)) {
          if (Date.now() >= deadline)
            throw new Error('process descendant inspection exceeded its deadline')
          try {
            lists.push(readFileSync(`${tasks}/${thread}/children`, 'utf8'))
          } catch (error) {
            if (!exited(error)) throw error
          }
        }
      } catch (error) {
        // an exiting parent or thread has no remaining children to inspect.
        if (!exited(error)) throw error
      }
    }
    children = lists.join(' ')
  } else {
    const windows = process.platform === 'win32'
    const filter = parents.map((pid) => `ParentProcessId=${pid}`).join(' OR ')
    // runner-toolchain-platform: win32
    const [command, args]: [string, string[]] = windows
      ? [
          'powershell.exe',
          [
            '-NoProfile',
            '-NonInteractive',
            '-Command',
            `Get-CimInstance Win32_Process -Filter '${filter}' | ForEach-Object { $_.ProcessId }`,
          ],
        ]
      : ['pgrep', ['-P', parents.join(',')]]
    const result = spawnSync(command, args, {
      encoding: 'utf8',
      stdio: ['ignore', 'pipe', 'pipe'],
      timeout: Math.max(1, timeoutMs),
      killSignal: 'SIGKILL',
      windowsHide: true,
    })
    // pgrep exits 1 when it matches nothing
    if (result.error || (result.status !== 0 && (windows || result.status !== 1))) {
      throw new Error(
        `could not inspect descendants of processes ${parents.join(',')}: ${
          result.error?.message ||
          result.stderr.trim() ||
          `${command} exited ${result.status}`
        }`,
      )
    }
    children = result.stdout
  }
  return [...new Set(children.trim().split(/\s+/).map(Number))].filter(
    (pid) => Number.isInteger(pid) && pid > 1 && !parents.includes(pid),
  )
}

// synchronous group-or-pid signal for `process.on('exit')` sweeps, where no
// async wait is possible. never throws: a dead group reads as ESRCH.
export function signalProcessGroup(child: ChildProcess, signal: NodeJS.Signals) {
  if (!child.pid) return
  try {
    process.kill(-child.pid, signal)
  } catch {
    try {
      process.kill(child.pid, signal)
    } catch {}
  }
}

// the pipe closes even on SIGKILL. journal each target before stopping it so
// an independent shell can terminate and resume it if this caller disappears.
async function protectProcessFreeze(rootPid: number) {
  const directory = mkdtempSync(join(tmpdir(), 'peach-process-freeze-'))
  const journal = join(directory, 'targets')
  writeFileSync(journal, `group ${rootPid}\npid ${rootPid}\n`, { mode: 0o600 })
  const guard = spawn(
    '/bin/sh',
    [
      '-c',
      `
    (
    journal=$1
    cleanup() {
      trap '' HUP INT TERM
      while read -r kind pid; do
        case $kind in
          group) target=-$pid ;;
          pid) target=$pid ;;
          *) continue ;;
        esac
        kill -TERM "$target" 2>/dev/null || :
        kill -CONT "$target" 2>/dev/null || :
      done < "$journal"
    }
    trap 'cleanup; exit 0' HUP INT TERM
    trap 'rm -f "$journal"; rmdir "\${journal%/*}"' EXIT
    printf 'ready\n'
    if ! IFS= read -r command <&3 || [ "$command" != disarm ]; then cleanup; fi
    ) &
  `,
      FREEZE_GUARD_NAME,
      journal,
    ],
    {
      detached: true,
      // the launcher exits before capture, reparenting the guard outside any
      // nested target tree. fd 3 survives that exit, unlike child.stdin.
      stdio: ['ignore', 'pipe', 'ignore', 'pipe'],
      windowsHide: true,
    },
  )
  let guardClosed = false
  const closed = new Promise<void>((resolveClose) =>
    guard.once('close', () => {
      guardClosed = true
      resolveClose()
    }),
  )
  const control = guard.stdio[3]
  const output = guard.stdout
  if (!(control instanceof Duplex) || !output) {
    guard.kill()
    await closed
    rmSync(directory, { recursive: true, force: true })
    throw new Error('process freeze guard control pipe is unavailable')
  }
  control.on('error', () => {})
  try {
    await new Promise<void>((resolveReady, reject) => {
      let readyOutput = ''
      let launcherExited = false
      const ready = () => {
        if (launcherExited && readyOutput.includes('ready\n')) resolveReady()
      }
      output.on('data', (bytes: Buffer) => {
        readyOutput += bytes.toString()
        ready()
      })
      guard.once('exit', (code, signal) => {
        if (code !== 0 || signal !== null) {
          reject(new Error('process freeze guard launcher failed'))
          return
        }
        launcherExited = true
        ready()
      })
      guard.once('error', reject)
      guard.once('close', () =>
        reject(new Error('process freeze guard exited before readiness')),
      )
    })
  } catch (error) {
    control.destroy()
    await closed
    rmSync(directory, { recursive: true, force: true })
    throw error
  }
  return {
    record(pid: number) {
      if (guardClosed || control.destroyed)
        throw new Error('process freeze guard exited during capture')
      appendFileSync(journal, `pid ${pid}\n`)
    },
    async release(disarm: boolean) {
      control.end(disarm ? 'disarm\n' : undefined)
      await closed
      rmSync(directory, { recursive: true, force: true })
    },
  }
}

// reparented members remain in the group; detached descendants need their
// recorded pids. both can leave zombies, which signal zero cannot distinguish
// from running processes. inspect their states together before confirming exit.
function processesHaveExited(pids: number[], pgid: number): boolean {
  const mayExist = [-pgid, ...pids].some((target) => {
    try {
      process.kill(target, 0)
      return true
    } catch (error) {
      return errorCode(error) !== 'ESRCH'
    }
  })
  if (!mayExist) return true
  const knownPids = new Set(pids)
  try {
    return !readProcessTable(EXIT_SCAN_TIMEOUT_MS).some(
      (row) => (row.pgid === pgid || knownPids.has(row.pid)) && !row.zombie,
    )
  } catch {
    // an unreadable process table cannot confirm exit.
    return false
  }
}

export function groupIsEmpty(pgid: number): boolean {
  return processesHaveExited([], pgid)
}

// older lock holders could leave groups without a monitor. a confined linux
// builder may be allowed to switch to the compiler uid but lack CAP_KILL.
export function killOrphanedProcessGroup(pgid: number, memberPid: number): boolean {
  if (!Number.isInteger(pgid) || pgid <= 1)
    throw new Error(`invalid process group ${pgid}`)
  try {
    process.kill(-pgid, 'SIGKILL')
    return true
  } catch (error) {
    const code = errorCode(error)
    if (code === 'ESRCH') return true
    if (code !== 'EPERM') throw error
  }
  if (process.platform !== 'linux' || process.getuid?.() !== 0) return false
  let status: string
  try {
    status = readFileSync(`/proc/${memberPid}/status`, 'utf8')
  } catch (error) {
    if (errorCode(error) === 'ENOENT') return true
    throw error
  }
  const uid = Number(/^Uid:\s+(\d+)/m.exec(status)?.[1])
  if (!Number.isInteger(uid) || uid === 0) return false
  return (
    spawnSync('/bin/kill', ['-KILL', '--', String(-pgid)], {
      uid,
      stdio: 'ignore',
      timeout: FORCED_EXIT_TIMEOUT_MS,
      killSignal: 'SIGKILL',
      windowsHide: true,
    }).status === 0
  )
}

async function waitForExit(
  pids: number[],
  pgid: number,
  timeoutMs: number,
): Promise<boolean> {
  const deadline = Date.now() + timeoutMs
  const gone = () => processesHaveExited(pids, pgid)
  while (Date.now() < deadline) {
    if (gone()) return true
    await sleep(50)
  }
  return gone()
}

// Windows has no process groups to signal: taskkill /T ends a process and every process it started
export async function terminateProcessTree(child: ChildProcess): Promise<void> {
  if (process.platform !== 'win32') return terminateProcessGroup(child, 'SIGKILL', 0)
  const pid = child.pid
  if (pid === undefined || child.exitCode !== null || child.signalCode !== null) return
  await new Promise<void>((resolve, reject) =>
    // runner-toolchain-platform: win32
    execFile(
      'taskkill',
      ['/PID', String(pid), '/T', '/F'],
      { windowsHide: true },
      (error) =>
        error && child.exitCode === null && child.signalCode === null
          ? reject(error)
          : resolve(),
    ),
  )
}

/**
 * stop one detached runtime and every process below it without touching any
 * other stack. the root group and each discovered child are stopped while the
 * tree is captured so no launcher can exit and reparent a detached child before
 * the first termination signal reaches it.
 */
export async function terminateProcessGroup(
  child: ChildProcess,
  signal: NodeJS.Signals = 'SIGTERM',
  gracefulTimeoutMs = GRACEFUL_TIMEOUT_MS,
): Promise<void> {
  if (!child.pid) {
    try {
      child.kill(signal)
    } catch {}
    return
  }

  // an exited root has already reparented its children to init, so `pgrep -P`
  // cannot find them and the group is the only survivor check left. when it
  // reads empty there is nothing to freeze, stop, or signal.
  if (child.exitCode !== null || child.signalCode !== null) {
    if (groupIsEmpty(child.pid)) return
  }

  if (
    ownedProcessGroups.has(child) &&
    child.exitCode === null &&
    child.signalCode === null
  ) {
    child.stdin!.end()
    if (await waitForExit([], child.pid, EXIT_SCAN_TIMEOUT_MS)) return
    throw new Error(`owned process group ${child.pid} exit could not be confirmed`)
  }

  const freeze = await protectProcessFreeze(child.pid)
  const descendants = new Set<number>()
  let inspectionError: Error | null = null
  let signaled = false
  let gracefulDeadline = 0
  try {
    signalProcessGroup(child, 'SIGSTOP')
    let parents = [child.pid]
    const inspectionDeadline = Date.now() + INSPECTION_TIMEOUT_MS
    while (parents.length > 0) {
      const remaining = inspectionDeadline - Date.now()
      if (remaining <= 0) {
        inspectionError = new Error('process descendant inspection exceeded its deadline')
        break
      }
      let children: number[]
      try {
        children = listProcessChildren(parents, remaining)
      } catch (error) {
        inspectionError = new Error(`could not inspect descendants: ${String(error)}`)
        break
      }
      const next: number[] = []
      for (const descendantPid of children) {
        if (!descendants.has(descendantPid)) {
          freeze.record(descendantPid)
          descendants.add(descendantPid)
          next.push(descendantPid)
          try {
            process.kill(descendantPid, 'SIGSTOP')
          } catch {}
        }
      }
      parents = next
    }

    gracefulDeadline = Date.now() + gracefulTimeoutMs
    try {
      process.kill(child.pid, signal)
    } catch {}
    signaled = true
  } finally {
    signalProcessGroup(child, 'SIGCONT')
    for (const pid of descendants) {
      try {
        process.kill(pid, 'SIGCONT')
      } catch {}
    }
    await freeze.release(signaled)
  }

  const pids = [child.pid, ...descendants]

  // let the root supervisor own graceful shutdown before signaling the
  // descendants it manages. sending every process the signal at once lets a
  // child exit reach the supervisor before its own signal handler runs.
  let rootExited = child.exitCode !== null || child.signalCode !== null
  if (!rootExited) {
    rootExited = await new Promise<boolean>((resolveExit) => {
      const onExit = () => {
        clearTimeout(deadlineTimer)
        resolveExit(true)
      }
      const deadlineTimer = setTimeout(
        () => {
          child.removeListener('exit', onExit)
          resolveExit(false)
        },
        Math.max(0, gracefulDeadline - Date.now()),
      )
      child.once('exit', onExit)
      if (child.exitCode !== null || child.signalCode !== null) {
        child.removeListener('exit', onExit)
        onExit()
      }
    })
  }

  if (rootExited) {
    signalProcessGroup(child, signal)
    for (const pid of descendants) {
      try {
        process.kill(pid, signal)
      } catch {}
    }
  }

  if (await waitForExit(pids, child.pid, Math.max(0, gracefulDeadline - Date.now()))) {
    if (inspectionError) throw inspectionError
    return
  }

  for (const pid of pids) {
    try {
      process.kill(pid, 'SIGKILL')
    } catch {}
  }
  signalProcessGroup(child, 'SIGKILL')
  const gone = await waitForExit(pids, child.pid, KILLED_EXIT_TIMEOUT_MS)
  if (!gone) {
    const survivors = new Error(
      `process group ${child.pid} exit could not be confirmed after SIGKILL`,
    )
    if (!inspectionError) throw survivors
    throw new Error(`${inspectionError.message}; ${survivors.message}`)
  }
  if (inspectionError) throw inspectionError
}
