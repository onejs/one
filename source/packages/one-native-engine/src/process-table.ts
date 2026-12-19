import { spawnSync } from 'node:child_process'
import { readFileSync, readdirSync } from 'node:fs'
import { endianness } from 'node:os'

export interface ProcessRow {
  pid: number
  pgid: number
  zombie: boolean
  start: number
}

// auxv reports the kernel's clock tick rate without requiring getconf. the
// shipped linux runtimes are 64-bit; both supported architectures use elf64.
function linuxClockTicks(): number {
  const auxv = readFileSync('/proc/self/auxv')
  const word = (offset: number) =>
    endianness() === 'LE' ? auxv.readBigUInt64LE(offset) : auxv.readBigUInt64BE(offset)
  for (let offset = 0; offset + 16 <= auxv.length; offset += 16) {
    if (word(offset) !== 17n) continue // at_clktck
    const ticks = Number(word(offset + 8))
    if (!Number.isSafeInteger(ticks) || ticks <= 0)
      throw new Error('unreadable process clock tick rate')
    return ticks
  }
  throw new Error('missing process clock tick rate')
}

let clockTicks: number | undefined

// Windows has no ps: CIM's Win32_Process holds what ps reads elsewhere, one line per match.
// chromium-admission.ts readChromiumQueue writes this query out, since an inlined copy cannot import it
export function windowsProcessLines(
  filter: string,
  expression: string,
  timeoutMs = 10_000,
) {
  const result = spawnSync(
    'powershell.exe',
    [
      '-NoProfile',
      '-NonInteractive',
      '-Command',
      `Get-CimInstance Win32_Process -Filter '${filter}' | ForEach-Object { ${expression} }`,
    ],
    {
      encoding: 'utf8',
      stdio: ['ignore', 'pipe', 'pipe'],
      timeout: timeoutMs,
      killSignal: 'SIGKILL',
      windowsHide: true,
    },
  )
  if (result.error || result.status !== 0)
    throw new Error(
      result.error?.message ||
        result.stderr.trim() ||
        `powershell exited ${result.status}`,
    )
  return result.stdout.split(/\r?\n/).filter((line) => line.trim())
}

// an unreadable table throws. only a process that exited during the scan can
// disappear, so permissions and malformed rows never look like an empty group.
// a named pid limits reads to that identity; groups use the full table.
export function readProcessTable(timeoutMs = 10_000, pid?: number): ProcessRow[] {
  if (process.platform === 'linux') {
    clockTicks ??= linuxClockTicks()
    const boot = /^btime (\d+)$/m.exec(readFileSync('/proc/stat', 'utf8'))
    if (!boot) throw new Error('unreadable process boot time')
    const bootMs = Number(boot[1]) * 1000
    const deadline = Date.now() + timeoutMs
    const rows: ProcessRow[] = []
    const names = pid === undefined ? readdirSync('/proc') : [String(pid)]
    for (const name of names) {
      if (!/^\d+$/.test(name)) continue
      if (Date.now() >= deadline)
        throw new Error('process inspection exceeded its deadline')
      let stat: string
      try {
        stat = readFileSync(`/proc/${name}/stat`, 'utf8')
      } catch (error) {
        if (
          error instanceof Error &&
          'code' in error &&
          (error.code === 'ENOENT' || error.code === 'ESRCH')
        )
          continue
        throw error
      }
      // comm can contain spaces, newlines and parentheses; fields begin after
      // its final closing parenthesis. state is field 3, pgrp 5, starttime 22.
      const fields = stat
        .slice(stat.lastIndexOf(')') + 2)
        .trim()
        .split(/\s+/)
      const pgid = Number(fields[2])
      const ticks = Number(fields[19])
      if (!fields[0] || !Number.isSafeInteger(pgid) || !Number.isSafeInteger(ticks))
        throw new Error(`unreadable process table row for ${name}`)
      rows.push({
        pid: Number(name),
        pgid,
        zombie: fields[0] === 'Z' || fields[0] === 'X',
        start: bootMs + (ticks * 1000) / clockTicks,
      })
    }
    return rows
  }
  const result = spawnSync(
    'ps',
    [
      ...(pid === undefined ? ['-A'] : ['-p', String(pid)]),
      '-o',
      'pid=,pgid=,stat=,lstart=',
    ],
    {
      encoding: 'utf8',
      env: { ...process.env, LC_ALL: 'C', TZ: 'UTC' },
      stdio: ['ignore', 'pipe', 'pipe'],
      timeout: timeoutMs,
      killSignal: 'SIGKILL',
      windowsHide: true,
    },
  )
  // ps returns one when the selected process has exited.
  if (
    !result.error &&
    pid !== undefined &&
    result.status === 1 &&
    !result.stdout.trim() &&
    !result.stderr.trim()
  )
    return []
  if (result.error || result.status !== 0)
    throw new Error(
      result.error?.message || result.stderr.trim() || `ps exited ${result.status}`,
    )
  const rows = result.stdout
    .split('\n')
    .filter((line) => line.trim())
    .map((line) => {
      const match = /^\s*(\d+)\s+(\d+)\s+(\S+)\s+(.+?)\s*$/.exec(line)
      if (!match) throw new Error(`unreadable process table row: ${line}`)
      const start = Date.parse(`${match[4]} UTC`)
      if (Number.isNaN(start))
        throw new Error(`unreadable process start time "${match[4]}"`)
      return {
        pid: Number(match[1]),
        pgid: Number(match[2]),
        zombie: match[3]!.startsWith('Z'),
        start,
      }
    })
  return pid === undefined ? rows : rows.filter((row) => row.pid === pid)
}
