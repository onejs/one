import { execFileSync, spawnSync } from 'node:child_process'
import { randomUUID } from 'node:crypto'
import {
  existsSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  statSync,
} from 'node:fs'
import { homedir, tmpdir } from 'node:os'
import { basename, dirname, join, resolve } from 'node:path'
import { setTimeout } from 'node:timers/promises'
import {
  type NativeProfileReport,
  asNum,
  asStr,
  isRecord,
  parseNativeReport,
  parseReportEnvelope,
  profileUUID,
  records,
  requestSimulatorProfile,
  runningSimulatorApps,
  symbolicateDiagnosticReports,
} from './perfNative'
import { summarizeCommitJournals } from './reactCommitJournal'
import {
  telemetryEvents,
  formatJournalWork,
  formatWork,
  summarizeJournalWork,
  summarizeWork,
} from './workNative'
import type { OneCliValues } from '../cli/cliArguments'

type Row = Record<string, unknown>
type Target = {
  kind: 'simulator' | 'phone'
  device: string
  bundleId: string
  name: string
  executable: string
}
type Incident = { at: number; summary: string }

const hostExecutable = 'PeachCoreHost'
const profilerDirectory = 'Library/Application Support/OneProfiler'

function record(value: unknown): Row | undefined {
  return isRecord(value) ? value : undefined
}

function jsonCommand(command: string, args: string[]): Row | undefined {
  const result = spawnSync(command, args, {
    encoding: 'utf8',
    timeout: 15_000,
    maxBuffer: 16 * 1024 * 1024,
    windowsHide: true,
  })
  return result.status === 0 ? record(JSON.parse(result.stdout)) : undefined
}

function deviceQuery(args: string[]): Row | undefined {
  return record(
    jsonCommand('xcrun', ['devicectl', ...args, '--timeout', '8', '--json-output', '-'])
      ?.result,
  )
}

function appInfo(app: string): Row | undefined {
  const info = join(app, 'Info.plist')
  if (existsSync(info))
    return jsonCommand('plutil', ['-convert', 'json', '-o', '-', info])
}

function simulators(udid?: string): Target[] {
  const list = jsonCommand('xcrun', ['simctl', 'list', 'devices', 'booted', '-j'])
  return Object.values(record(list?.devices) ?? {})
    .flatMap(records)
    .flatMap((sim) => {
      const device = asStr(sim.udid)
      if (!device || (udid && device.toUpperCase() !== udid)) return []
      return runningSimulatorApps(device).flatMap((bundleId) => {
        const container = spawnSync(
          'xcrun',
          ['simctl', 'get_app_container', device, bundleId, 'app'],
          { encoding: 'utf8', timeout: 5000, windowsHide: true },
        )
        if (container.status !== 0) return []
        const info = appInfo(container.stdout.trim())
        const executable = asStr(info?.CFBundleExecutable)
        if (!executable || (!info?.OneV3App && executable !== hostExecutable)) return []
        return {
          kind: 'simulator',
          device,
          bundleId,
          name: asStr(sim.name),
          executable,
        } satisfies Target
      })
    })
}

function phones(local: Map<string, string>, udid?: string): Target[] {
  return records(deviceQuery(['list', 'devices'])?.devices).flatMap((device) => {
    const hw = record(device.hardwareProperties)
    const connection = record(device.connectionProperties)
    const id = asStr(device.identifier)
    if (
      !id ||
      hw?.platform !== 'iOS' ||
      hw.reality !== 'physical' ||
      (udid && asStr(hw.udid).toUpperCase() !== udid) ||
      connection?.pairingState !== 'paired'
    )
      return []
    const processes = deviceQuery(['device', 'info', 'processes', '--device', id])
    if (!processes) return []
    const executables = new Set(
      records(processes.runningProcesses).map((proc) => asStr(proc.executable)),
    )
    const apps = deviceQuery(['device', 'info', 'apps', '--device', id])
    return records(apps?.apps).flatMap((app) => {
      const bundleId = asStr(app.bundleIdentifier)
      const url = asStr(app.url)
      const executable = local.get(bundleId) ?? hostExecutable
      if (!bundleId || !url || !executables.has(url.replace(/\/?$/, '/') + executable))
        return []
      return {
        kind: 'phone',
        device: id,
        bundleId,
        name: asStr(record(device.deviceProperties)?.name),
        executable,
      } satisfies Target
    })
  })
}

function runningTarget(directories: string[], udid?: string): Target {
  if (process.platform !== 'darwin')
    throw new Error(
      'Live iOS diagnostics require macOS with Xcode. Use --telemetry for saved data.',
    )
  const targets = simulators(udid)
  const local = new Map<string, string>()
  for (const directory of directories) {
    for (const entry of readdirSync(directory, { withFileTypes: true })) {
      if (!entry.isDirectory() || !entry.name.endsWith('.app')) continue
      const info = appInfo(join(directory, entry.name))
      const bundle = asStr(info?.CFBundleIdentifier)
      const executable = asStr(info?.CFBundleExecutable)
      if (bundle && executable && (info?.OneV3App || executable === hostExecutable))
        local.set(bundle, executable)
    }
  }
  const matching = targets.filter((target) => local.has(target.bundleId))
  if (matching.length === 1) return matching[0]!
  if (!targets.length || (local.size && !matching.length)) {
    const connected = phones(local, udid)
    const phone = connected.filter((target) => local.has(target.bundleId))
    if (phone.length === 1) return phone[0]!
    targets.push(...connected)
  }
  if (targets.length === 1) return targets[0]!
  if (targets.length > 1)
    throw new Error(
      `Multiple One apps are running (${targets.map((target) => `${target.bundleId} on ${target.name}`).join(', ')}). ${udid ? 'Leave one running' : 'Select a device with --device <UDID>'} or use --telemetry.`,
    )
  throw new Error(
    'No running One iOS app found. Open the app on a simulator or paired iPhone, or use --telemetry.',
  )
}

function copyDeviceFile(
  device: string,
  domain: string,
  source: string,
  destination: string,
  bundleId?: string,
) {
  return (
    spawnSync(
      'xcrun',
      [
        'devicectl',
        'device',
        'copy',
        'from',
        '--device',
        device,
        '--domain-type',
        domain,
        ...(bundleId ? ['--domain-identifier', bundleId] : []),
        '--source',
        source,
        '--destination',
        destination,
        '--timeout',
        '8',
      ],
      { stdio: 'ignore', timeout: 10_000, windowsHide: true },
    ).status === 0
  )
}

async function liveReport(target: Target, seconds: number, scratch: string) {
  const id = randomUUID()
  const durationMs = Math.round(seconds * 1000)
  let raw: string
  if (target.kind === 'simulator') {
    raw = await requestSimulatorProfile(
      target.device,
      target.bundleId,
      {
        id,
        action: 'capture',
        durationMs,
        sampleJs: true,
        react: true,
        diagnose: true,
      },
      durationMs + 10_000,
    )
  } else {
    execFileSync(
      'xcrun',
      [
        'devicectl',
        'device',
        'process',
        'launch',
        '--device',
        target.device,
        '--payload-url',
        `one://__one_profiler/capture?id=${id}&duration=${seconds}&diagnose=1`,
        '--',
        target.bundleId,
      ],
      { stdio: ['ignore', 'pipe', 'pipe'], timeout: 20_000, windowsHide: true },
    )
    await setTimeout(durationMs + 1500)
    const result = `result-${id}.json`
    const local = join(scratch, result)
    if (
      !copyDeviceFile(
        target.device,
        'appDataContainer',
        `${profilerDirectory}/${result}`,
        local,
        target.bundleId,
      )
    )
      throw new Error(
        'The iPhone profiler response could not be read. Use a development-signed app with accessible app data or pass --telemetry.',
      )
    raw = readFileSync(local, 'utf8')
  }
  const { ok, report, error } = parseReportEnvelope(raw)
  if (!ok || !report) throw new Error(error || 'The profiler returned no capture.')
  return report
}

function artifactRoots(input: string | undefined): string[] {
  const cwd = process.cwd()
  const roots = new Set([...(input ? [dirname(resolve(input))] : []), cwd])
  for (let dir = cwd; ; dir = dirname(dir)) {
    roots.add(join(dir, '.one/native'))
    roots.add(join(dir, 'scripts/tmp/peach-core-closure'))
    if (dirname(dir) === dir) break
  }
  for (const dir of ['build', 'dist', 'out']) roots.add(join(cwd, dir))
  if (process.env.PEACH_CLOSURE_OUT) roots.add(resolve(process.env.PEACH_CLOSURE_OUT))
  return [...roots].filter((path) =>
    statSync(path, { throwIfNoEntry: false })?.isDirectory(),
  )
}

function artifactDirectories(roots: string[]): string[] {
  return [
    ...new Set(
      roots.flatMap((root) => [
        root,
        join(root, 'ios'),
        join(root, 'ios-simulator'),
        ...readdirSync(root, { withFileTypes: true })
          .filter((entry) => entry.isDirectory() && entry.name.endsWith('.xcarchive'))
          .map((entry) => join(root, entry.name)),
      ]),
    ),
  ].filter((path) => statSync(path, { throwIfNoEntry: false })?.isDirectory())
}

function findSourceMaps(directories: string[], uuid: string) {
  const names = [
    `OneJavaScriptSourceMaps-${uuid.toUpperCase()}.json`,
    `OneJavaScriptSourceMaps-${uuid.toLowerCase()}.json`,
  ]
  for (const directory of directories)
    for (const name of names) {
      const path = join(directory, name)
      if (existsSync(path)) return path
    }
  return process.platform === 'darwin'
    ? spawnSync('mdfind', ['-name', names[0]!], {
        encoding: 'utf8',
        timeout: 5000,
        windowsHide: true,
      })
        .stdout?.split('\n')
        .find((path) => names.includes(basename(path)) && existsSync(path))
    : undefined
}

function crashReport(raw: string, target: Target, cutoff: number): Incident | undefined {
  const split = raw.indexOf('\n')
  if (split < 0) return
  try {
    const header = record(JSON.parse(raw.slice(0, split)))
    if (header?.bundleID !== target.bundleId) return
    const at = Date.parse(asStr(header.timestamp))
    if (!Number.isFinite(at) || at < cutoff) return
    const details = record(JSON.parse(raw.slice(split + 1)))
    const path = asStr(details?.procPath)
    if (
      target.kind === 'simulator' &&
      path.includes('/CoreSimulator/Devices/') &&
      !path.includes(`/${target.device}/`)
    )
      return
    const exception = record(details?.exception)
    return {
      at,
      summary:
        [asStr(exception?.type), asStr(exception?.signal)].filter(Boolean).join(' ') ||
        'App crashed',
    }
  } catch {
    return
  }
}

function recentCrashes(target: Target, cutoff: number, scratch: string) {
  const incidents: Incident[] = []
  const read = (file: string) => {
    if ((statSync(file, { throwIfNoEntry: false })?.mtimeMs ?? 0) < cutoff) return
    const incident = crashReport(readFileSync(file, 'utf8'), target, cutoff)
    if (incident) incidents.push(incident)
  }
  if (target.kind === 'simulator') {
    const logs = join(homedir(), 'Library/Logs')
    const directories = [
      join(logs, 'DiagnosticReports'),
      join(logs, 'CoreSimulator', target.device, 'CrashReporter', 'DiagnosticLogs'),
    ]
    for (const directory of directories) {
      if (!existsSync(directory)) continue
      for (const entry of readdirSync(directory, { withFileTypes: true }))
        if (
          entry.isFile() &&
          entry.name.startsWith(target.executable + '-') &&
          entry.name.endsWith('.ips')
        )
          read(join(directory, entry.name))
    }
    return { checked: true, incidents }
  }
  const result = deviceQuery([
    'device',
    'info',
    'files',
    '--device',
    target.device,
    '--domain-type',
    'systemCrashLogs',
    '--no-recurse',
  ])
  if (!Array.isArray(result?.files)) return { checked: false, incidents }
  const names = records(result.files)
    .map((file) => asStr(file.relativePath) || asStr(file.name))
    .filter((name) => name.startsWith(target.executable + '-') && name.endsWith('.ips'))
    .sort()
    .reverse()
    .slice(0, 10)
  let checked = true
  for (const name of names) {
    const local = join(scratch, basename(name))
    if (copyDeviceFile(target.device, 'systemCrashLogs', name, local)) read(local)
    else checked = false
  }
  return { checked, incidents }
}

function readTelemetry(file: string) {
  const journals: Row[] = []
  const reports: { report: NativeProfileReport; at: number }[] = []
  const snapshots: { snapshot: Row; at: number }[] = []
  const incidents: Incident[] = []
  for (const row of telemetryEvents(file)) {
    const details = record(row.details) ?? row
    const journal = Array.isArray(details.kinds) && Array.isArray(details.events)
    if (journal) journals.push(details)
    const at = asNum(row.tsMs) || Date.parse(asStr(row.utc) || asStr(row.timestamp))
    const capturedAt = asNum(details.timeMs) || at
    if (journal || Array.isArray(details.workWindows))
      snapshots.push({
        snapshot: details,
        at: capturedAt || asNum(details.startWallMs) + asNum(details.durationMs),
      })
    const name = asStr(row.name)
    if (
      profileUUID.test(asStr(details.executableUUID)) &&
      (name === 'perf.one_profiler' || 'spans' in details || 'worstStall' in details)
    ) {
      const report = parseNativeReport(details)!
      if (!report.budget && Array.isArray(details.alarms))
        report.budget = { alarms: details.alarms }
      reports.push({
        report,
        at: report.startWallMs ? report.startWallMs + report.durationMs : at,
      })
    }
    // native reports use the upload filename as the event name.
    if (details.reason === 'native-crash' && Number.isFinite(capturedAt)) {
      const signal = asNum(details.signal)
      const exception = asStr(record(details.objcException)?.name)
      incidents.push({
        at: capturedAt,
        summary: [details.reason, signal && `signal ${signal}`, exception]
          .filter(Boolean)
          .join(' '),
      })
    } else if (
      Number.isFinite(at) &&
      /(?:^|[._-])(?:crash|error|fatal)(?:$|[._-])/i.test(name)
    ) {
      incidents.push({
        at,
        summary: [name, asStr(details.message).split('\n', 1)[0]?.slice(0, 160)]
          .filter(Boolean)
          .join(' '),
      })
    }
  }
  if (!reports.length && !journals.length && !snapshots.length)
    throw new Error(
      `No One snapshots, timelines or diagnostic journals found in ${file}.`,
    )
  return { reports, incidents, journals, snapshots }
}

function spanRates(reports: NativeProfileReport[]) {
  const groups = new Map<
    string,
    {
      route: string
      target: string
      duration: number
      busy: number
      frames: number
      frameDuration: number
    }
  >()
  for (const report of reports) {
    for (const span of report.spans) {
      const kind = asStr(span.kind)
      const duration = asNum(span.durationMs)
      if ((kind !== 'scroll' && kind !== 'idle') || duration <= 0) continue
      const route = asStr(span.route) || report.route || 'unknown'
      const target = kind === 'scroll' ? asStr(span.target) || route : ''
      const key = JSON.stringify([route, target])
      const group = groups.get(key) ?? {
        route,
        target,
        duration: 0,
        busy: 0,
        frames: 0,
        frameDuration: 0,
      }
      group.duration += duration
      group.busy += asNum(span.mainThreadBusyMs)
      const frames = asNum(span.frames)
      const fps = asNum(span.fps)
      if (frames > 0 && fps > 0) {
        group.frames += frames
        group.frameDuration += frames / fps
      }
      groups.set(key, group)
    }
  }
  return [...groups.values()].map(
    ({ route, target, duration, busy, frames, frameDuration }) => ({
      route,
      target,
      busyMsPerSec: (busy * 1000) / duration,
      fps: frameDuration > 0 ? frames / frameDuration : null,
    }),
  )
}

function summarize(reports: NativeProfileReport[], journals: Row[], cutoff: number) {
  const rates = spanRates(reports)
  const idle = rates.filter((rate) => !rate.target)
  let idleSeconds = 0
  let idleBusyMs = 0
  const alarms = new Map<string, { title: string; detail: string; windows: number }>()
  for (const report of reports) {
    const state = record(report.budget?.idle)
    const seconds = asNum(state?.seconds)
    idleSeconds += seconds
    idleBusyMs += seconds * asNum(state?.busyMsPerSec)
    for (const alarm of records(report.budget?.alarms)) {
      const kind = asStr(alarm.kind)
      if (!kind) continue
      alarms.set(kind, {
        title: asStr(alarm.title) || kind,
        detail: asStr(alarm.detail),
        windows: (alarms.get(kind)?.windows ?? 0) + 1,
      })
    }
  }
  const byDuration = (a: Row, b: Row) => asNum(b.durationMs) - asNum(a.durationMs)
  return {
    profileWindows: reports.length,
    reactSessions: summarizeCommitJournals(journals, cutoff),
    scroll: rates.filter((rate) => rate.target),
    idle,
    idleBusyMsPerSec: idleSeconds > 0 ? idleBusyMs / idleSeconds : null,
    budgetWindows: reports.filter((report) => Array.isArray(report.budget?.alarms))
      .length,
    alarms: [...alarms.values()],
    stallCount: reports.reduce((sum, report) => sum + report.turnsOver16ms, 0),
    stalls: reports
      .map((report) => report.worstStall)
      .filter(isRecord)
      .sort(byDuration)
      .slice(0, 3),
    slowBridgeCount: reports.reduce((sum, report) => sum + report.slowBridgeTotal, 0),
    slowBridgeCalls: reports
      .flatMap((report) => report.slowBridgeCalls)
      .sort((a, b) => byDuration(a, b) || asNum(b.bytes) - asNum(a.bytes))
      .slice(0, 3),
  }
}

function printDiagnosis(result: {
  source: string
  captureError?: string
  performance: ReturnType<typeof summarize>
  crashes: ReturnType<typeof recentCrashes>
  missingSymbols: string[]
  work: ReturnType<typeof summarizeWork>
  journalWork: ReturnType<typeof summarizeJournalWork>
  hasProfilerReports: boolean
}) {
  const { performance: perf, crashes } = result
  const lines = [`One diagnostics for ${result.source}`]
  if (result.captureError) {
    lines.push(`Capture failed. ${result.captureError}`)
  } else {
    lines.push(...formatWork(result.work), ...formatJournalWork(result.journalWork), '')
    if (!result.hasProfilerReports) lines.push('Profiler snapshots unavailable.')
    else {
      const rate = (busy: number) => `${busy.toFixed(1)} ms/s busy`
      const fps = (value: number | null) =>
        value === null ? '' : `${value.toFixed(1)} FPS, `
      for (const scroll of perf.scroll) {
        const idle = perf.idle.find((row) => row.route === scroll.route)
        const comparison = idle
          ? ` · idle ${fps(idle.fps)}${rate(idle.busyMsPerSec)}`
          : ''
        lines.push(
          `  ${scroll.route} · ${scroll.target} scroll ${fps(scroll.fps)}${rate(scroll.busyMsPerSec)}${comparison}`,
        )
      }
      if (!perf.scroll.length) lines.push('  No completed scrolls in this window.')
      for (const idle of perf.idle)
        if (!perf.scroll.some((scroll) => scroll.route === idle.route))
          lines.push(`  ${idle.route} idle ${fps(idle.fps)}${rate(idle.busyMsPerSec)}`)
      if (perf.idleBusyMsPerSec !== null)
        lines.push(`  Idle across the capture averaged ${rate(perf.idleBusyMsPerSec)}.`)
      lines.push('')
      if (perf.alarms.length) {
        lines.push('Budget alarms')
        for (const alarm of perf.alarms) lines.push(`  ${alarm.title} · ${alarm.detail}`)
      } else {
        lines.push(perf.budgetWindows ? 'No budget alarms.' : 'Budget data unavailable.')
      }
      const frames = (row: Row) => {
        const stack = Array.isArray(row.stack)
          ? row.stack.filter((frame): frame is string => typeof frame === 'string')
          : []
        const indexes = new Set(
          stack
            .slice(-3)
            .map((_, index) => stack.length - 3 + index)
            .filter((index) => index >= 0),
        )
        for (const layer of ['JS:', 'Bridge:', 'Native:']) {
          const index = stack.findLastIndex((frame) => frame.startsWith(layer))
          if (index >= 0) indexes.add(index)
        }
        for (const index of [...indexes].sort((a, b) => a - b))
          lines.push(`    ${stack[index]}`)
      }
      if (perf.stalls.length) {
        lines.push(
          '',
          perf.stallCount
            ? `Longest stalls (${perf.stallCount} turns over 16 ms)`
            : 'Longest stalls',
        )
        for (const stall of perf.stalls) {
          lines.push(
            `  ${asNum(stall.durationMs).toFixed(1)} ms in ${asStr(stall.phase) || 'unknown phase'} on ${asStr(stall.route) || 'unknown route'}`,
          )
          frames(stall)
        }
      } else {
        lines.push('No main-thread stalls recorded.')
      }
      if (perf.slowBridgeCalls.length) {
        lines.push(
          '',
          `Slow bridge calls (${Math.max(perf.slowBridgeCount, perf.slowBridgeCalls.length)} recorded)`,
        )
        for (const call of perf.slowBridgeCalls)
          lines.push(
            `  ${asStr(call.op)} took ${asNum(call.durationMs).toFixed(1)} ms and moved ${(asNum(call.bytes) / 1024).toFixed(1)} KB on ${asStr(call.route) || 'unknown route'}`,
          )
      } else {
        lines.push('No slow bridge calls recorded.')
      }
    }
  }
  for (const session of perf.reactSessions) {
    const pct = (n: number | null) => (n === null ? 'unknown' : n.toFixed(1) + '%')
    lines.push(
      `  React · ${new Date(session.launchTimeMs).toISOString()} · ${session.syncCount}/${session.count} synchronous (${pct(session.syncCommitPct)} of commits, ${pct(session.syncTimePct)} of render + commit time)`,
      `    ${session.storeSyncCount} synchronous commits included an external-store refresh.`,
      `    ${session.lastQuarterStarts}/${session.measuredStarts} measured commits started in the last quarter of a frame and ${session.pastDeadlineStarts} started past its target.`,
    )
    if (session.observedScrollDeadlines)
      lines.push(
        `    ${session.commitsBeforeLateScrollDeadline}/${session.observedScrollDeadlines} commits during scroll preceded a late post-CA callback.`,
      )
    if (session.updateToMountP95Ms !== null)
      lines.push(
        `    Update to native mount p95 ${session.updateToMountP95Ms.toFixed(1)} ms.`,
      )
  }
  if (!result.captureError && !perf.profileWindows && !perf.reactSessions.length)
    lines.push('React lane accounting is unavailable in this timeline.')
  if (crashes.incidents.length) {
    lines.push('', 'Recent crashes and errors')
    for (const incident of crashes.incidents.slice(0, 3))
      lines.push(`  ${new Date(incident.at).toISOString()} · ${incident.summary}`)
  } else {
    lines.push(
      crashes.checked ? 'No recent crashes or errors found.' : 'Crash logs unavailable.',
    )
  }
  for (const missing of result.missingSymbols) lines.push(missing)
  console.log(lines.join('\n'))
}

function seconds(value: string, flag: string): number {
  const match = /^(\d+(?:\.\d+)?)([smhd]?)$/.exec(value)
  const scale = new Map([
    ['m', 60],
    ['h', 3600],
    ['d', 86400],
  ])
  const parsed = Number(match?.[1]) * (scale.get(match?.[2] ?? '') ?? 1)
  if (!Number.isFinite(parsed) || parsed <= 0)
    throw new Error(`${flag} requires a positive duration, such as 10s.`)
  return parsed
}

export async function runDiagnoseNative(values: OneCliValues): Promise<number> {
  if (values.telemetry !== undefined && values.device !== undefined)
    throw new Error('--device selects a running app and cannot be used with --telemetry.')
  if (values.telemetry !== undefined && values.capture !== undefined)
    throw new Error(
      '--capture applies to a running app. Use --telemetry on its own to read saved data.',
    )
  const lookbackMs =
    values.since === undefined ? undefined : seconds(values.since, '--since') * 1000
  const duration = values.capture === undefined ? 6 : seconds(values.capture, '--capture')
  if (duration * 1000 > 2_147_000_000 || duration * 1000 < 1)
    throw new Error('--capture duration is outside the supported range.')
  const reports: NativeProfileReport[] = []
  const workSnapshots: Row[] = []
  let source: string
  let captureError: string | undefined
  let crashes: ReturnType<typeof recentCrashes>
  const journals: Row[] = []
  let cutoff = -Infinity
  const directories = artifactDirectories(artifactRoots(values.telemetry))
  if (values.telemetry !== undefined) {
    source = basename(values.telemetry)
    const telemetry = readTelemetry(values.telemetry)
    const end = telemetry.reports.reduce(
      (latest, row) => Math.max(latest, row.at || 0),
      Math.max(
        telemetry.journals.reduce(
          (latest, row) => Math.max(latest, asNum(row.timeMs)),
          0,
        ),
        telemetry.snapshots.reduce((latest, row) => Math.max(latest, row.at || 0), 0),
      ),
    )
    if (lookbackMs !== undefined && !end)
      throw new Error('--since requires timestamps in the saved telemetry.')
    cutoff = lookbackMs === undefined ? -Infinity : end - lookbackMs
    for (const journal of telemetry.journals)
      if (asNum(journal.timeMs) >= cutoff) journals.push(journal)
    for (const row of telemetry.reports.sort((a, b) => a.at - b.at))
      if (row.at >= cutoff || (lookbackMs === undefined && !Number.isFinite(row.at)))
        reports.push(row.report)
    for (const row of telemetry.snapshots)
      if (row.at >= cutoff || (lookbackMs === undefined && !Number.isFinite(row.at)))
        workSnapshots.push(row.snapshot)
    crashes = {
      checked: true,
      incidents: telemetry.incidents.filter((incident) => incident.at >= cutoff),
    }
  } else {
    const target = runningTarget(directories, values.device?.toUpperCase())
    source = `${target.bundleId} on ${target.name}`
    const scratch = mkdtempSync(join(tmpdir(), 'one-diagnose-'))
    try {
      try {
        const report = await liveReport(target, duration, scratch)
        reports.push(report)
        workSnapshots.push({
          workWindows: report.workWindows,
          build: report.build,
          executableUUID: report.executableUUID,
        })
      } catch (error) {
        captureError =
          error instanceof Error ? error.message.split('\n')[0] : String(error)
      }
      try {
        crashes = recentCrashes(target, Date.now() - (lookbackMs ?? 86_400_000), scratch)
      } catch {
        crashes = { checked: false, incidents: [] }
      }
    } finally {
      rmSync(scratch, { recursive: true, force: true })
    }
  }

  const groups = new Map<string, NativeProfileReport[]>()
  for (const report of reports) {
    const uuid = report.executableUUID.toUpperCase()
    const group = groups.get(uuid) ?? []
    group.push(report)
    groups.set(uuid, group)
  }
  const missingSymbols: string[] = []
  for (const [uuid, group] of groups) {
    if (!profileUUID.test(uuid)) continue
    const path = findSourceMaps(directories, uuid)
    const symbols = symbolicateDiagnosticReports(group, uuid, path, directories)
    const missing = [!path && 'JavaScript source maps', !symbols && 'dSYM'].filter(
      Boolean,
    )
    if (missing.length)
      missingSymbols.push(`Missing ${missing.join(' and ')} for ${uuid}.`)
  }
  crashes.incidents.sort((a, b) => b.at - a.at)
  for (const report of reports) {
    if (report.commitJournal)
      journals.push({
        ...report.commitJournal,
        build: report.build,
        executableUUID: report.executableUUID,
      })
  }
  const result = {
    source,
    captureError,
    performance: summarize(reports, journals, cutoff),
    hasProfilerReports: reports.length > 0,
    work: summarizeWork(workSnapshots),
    journalWork: summarizeJournalWork(workSnapshots),
    crashes,
    missingSymbols,
  }
  if (values.json) console.log(JSON.stringify(result, null, 2))
  else printDiagnosis(result)
  return captureError ? 1 : 0
}
