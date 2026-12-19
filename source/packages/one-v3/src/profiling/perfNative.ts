import { execFileSync, spawnSync } from 'node:child_process'
import { randomUUID } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import { SourceMapTrace } from '../../../one-bundler/src/sourceMap'
import { parseOneOptions, type OneCliValues } from '../cli/cliArguments'
import {
  telemetryEvents,
  formatJournalWork,
  formatWork,
  summarizeJournalWork,
  summarizeWork,
} from './workNative'

type NativeProfileJsTiers = {
  aot: number
  interpreter: number
  interpreterBuiltin: number
  jit: number
  host: number
  native: number
  regexp: number
  wasm: number
  unknown: number
}

type NativeProfileFunction = {
  name: string
  url: string
  line: number
  column: number
  tier?: string
  builtin?: boolean
  selfMs: number
  totalMs: number
  selfSamples: number
  totalSamples: number
  selfPct: number
}

type NativeProfileComponent = {
  name: string
  commits: number
  renders: number
  totalMs: number
  maxMs: number
}

export type NativeProfileReparent = {
  name: string
  commits: number
  count: number
  maxSubtree: number
  keyChanged: boolean
  previousParent: string
  nextParent: string
}

export type NativeProfileCommitSummary = {
  commit: number
  atMs: number
  durationMs: number
  flushMs: number
  interaction: boolean
  lane: string
  componentCount: number
  renderCount: number
  rootTrigger: {
    component: string
    hook?: string
    trigger?: string
  } | null
  topComponents: string[]
}

export type NativeProfileReactBreakdown = Record<string, { renders: number; ms: number }>

export type NativeProfileReport = {
  schema: number
  bundleId: string
  build: string
  executableUUID: string
  route: string
  startWallMs: number
  durationMs: number
  frames: number
  droppedFrames: number
  fps: number
  longestFrameMs: number
  mainThreadBusyMs: number
  mainThreadBusyPct: number
  jsMs: number
  nativeMs: number
  phases: Record<string, number>
  jsSamples: number
  jsTiers?: NativeProfileJsTiers
  topJsFunctions: NativeProfileFunction[]
  topJsCallers?: NativeProfileFunction[]
  topInterpretedJsFunctions?: NativeProfileFunction[]
  commitJournal?: Record<string, unknown>
  reactCommits: number
  topReactComponents: NativeProfileComponent[]
  heaviestReactCommits?: NativeProfileCommitSummary[]
  reactBreakdown?: NativeProfileReactBreakdown
  reparentedSubtrees?: NativeProfileReparent[]
  nativeSamples: number
  topNativeSelf: Record<string, unknown>[]
  topNativeInclusive: Record<string, unknown>[]
  topNativeStacks: Record<string, unknown>[]
  turnsOver16ms: number
  worstStall: Record<string, unknown> | null
  slowBridgeCalls: Record<string, unknown>[]
  slowBridgeTotal: number
  budget: Record<string, unknown> | null
  spans: Record<string, unknown>[]
  workWindows: Record<string, unknown>[]
  files: {
    cpuprofile: string
    trace: string
    summary: string
  }
}

type SourceMapBundle = {
  directory: string
  compiled: { offset: number; name: string }[]
  compiledEnd: number
  rawMaps: Record<string, string>
  decoded: Map<string, SourceMapTrace | null>
  declByFileAndName: Map<string, number>
  declByName: Map<string, { file: string; line: number }>
  demangledCache: Map<string, { name?: string; source?: string; line?: number } | null>
}

function loadSourceMapsBundle(
  sourceMapsPath: string | undefined,
  executableUUID: string,
): SourceMapBundle {
  const empty: SourceMapBundle = {
    directory: '',
    compiled: [],
    compiledEnd: 0,
    rawMaps: {},
    decoded: new Map(),
    declByFileAndName: new Map(),
    declByName: new Map(),
    demangledCache: new Map(),
  }
  if (!sourceMapsPath) return empty
  let targetFile = resolve(sourceMapsPath)
  if (existsSync(targetFile) && statSync(targetFile).isDirectory()) {
    const expected = `OneJavaScriptSourceMaps-${executableUUID}.json`
    const direct = join(targetFile, expected)
    if (existsSync(direct)) {
      targetFile = direct
    } else {
      const files = readdirSync(targetFile).filter(
        (name) => name.startsWith('OneJavaScriptSourceMaps-') && name.endsWith('.json'),
      )
      const candidate = files.find(
        (name) =>
          !executableUUID || name.toLowerCase().includes(executableUUID.toLowerCase()),
      )
      if (!candidate) {
        if (executableUUID) {
          const found = files.map((name) =>
            name.replace(/^OneJavaScriptSourceMaps-|\.json$/g, ''),
          )
          const foundNote = found.length
            ? ` (found: ${found.slice(0, 4).join(', ')})`
            : ' (directory has no OneJavaScriptSourceMaps-*.json files)'
          console.error(
            `WARNING: no source maps matching executable UUID ${executableUUID} in ${sourceMapsPath}${foundNote}; JS symbols will remain mangled. Check that the running app matches this build.`,
          )
        }
        return empty
      }
      targetFile = join(targetFile, candidate)
    }
  }
  if (!existsSync(targetFile)) {
    console.error(
      `WARNING: source maps path does not exist (${sourceMapsPath}); JS symbols will remain mangled.`,
    )
    return empty
  }
  empty.directory = dirname(targetFile)
  const parsed: unknown = JSON.parse(readFileSync(targetFile, 'utf8'))
  if (!parsed || typeof parsed !== 'object') return empty
  const imageUUID = Reflect.get(parsed, 'imageUUID')
  if (
    executableUUID &&
    typeof imageUUID === 'string' &&
    imageUUID.toLowerCase() !== executableUUID.toLowerCase()
  ) {
    throw new Error(
      `Source map UUID ${imageUUID} does not match executable ${executableUUID}`,
    )
  }
  const mapsObj = Reflect.get(parsed, 'maps')
  if (mapsObj && typeof mapsObj === 'object') {
    for (const [key, value] of Object.entries(mapsObj)) {
      if (typeof value === 'string') empty.rawMaps[key] = value
    }
  }
  const compiledFrames = Reflect.get(parsed, 'compiledFrames')
  const entries =
    compiledFrames && typeof compiledFrames === 'object'
      ? Reflect.get(compiledFrames, 'entries')
      : null
  const end =
    compiledFrames && typeof compiledFrames === 'object'
      ? Reflect.get(compiledFrames, 'end')
      : null
  if (typeof end === 'number') empty.compiledEnd = end
  if (Array.isArray(entries)) {
    const frameRe = /^(\S+)\s+.*one-native-aot\/([a-f0-9]{64}\.[a-z.]+):(\d+)$/
    for (const entry of entries) {
      if (!entry || typeof entry !== 'object') continue
      const name = Reflect.get(entry, 'name')
      if (typeof name !== 'string') continue
      const offset = Reflect.get(entry, 'offset')
      if (typeof offset === 'number') empty.compiled.push({ offset, name })
      const match = frameRe.exec(name)
      if (!match) continue
      const fn = match[1]!
      const file = match[2]!
      const line = Number(match[3])
      if (fn.startsWith('(')) continue
      const fk = `${file}|${fn}`
      if (!empty.declByFileAndName.has(fk)) empty.declByFileAndName.set(fk, line)
      if (!empty.declByName.has(fn)) empty.declByName.set(fn, { file, line })
    }
  }
  return empty
}

function getDecodedMap(bundle: SourceMapBundle, fileKey: string): SourceMapTrace | null {
  if (bundle.decoded.has(fileKey)) return bundle.decoded.get(fileKey) ?? null
  const raw = bundle.rawMaps[fileKey]
  let map: SourceMapTrace | null
  try {
    map = raw ? new SourceMapTrace(raw) : null
  } catch {
    map = null
  }
  bundle.decoded.set(fileKey, map)
  return map
}

function demangleAotSymbol(
  bundle: SourceMapBundle,
  fileKey: string | undefined,
  fnName: string,
): { name?: string; source?: string; line?: number } | null {
  if (!fnName || fnName.startsWith('(')) return null
  const cacheKey = `${fileKey ?? ''}|${fnName}`
  if (bundle.demangledCache.has(cacheKey))
    return bundle.demangledCache.get(cacheKey) ?? null
  let resolvedFile = fileKey
  let declLine = fileKey
    ? bundle.declByFileAndName.get(`${fileKey}|${fnName}`)
    : undefined
  if (declLine === undefined) {
    const byName = bundle.declByName.get(fnName)
    if (byName) {
      resolvedFile = byName.file
      declLine = byName.line
    }
  }
  if (!resolvedFile || declLine === undefined) {
    bundle.demangledCache.set(cacheKey, null)
    return null
  }
  const map = getDecodedMap(bundle, resolvedFile)
  if (!map) {
    bundle.demangledCache.set(cacheKey, null)
    return null
  }
  const position = map.firstPosition(declLine - 1, true)
  const out = position && {
    name: position.name,
    source: position.source,
    line: position.line + 1,
  }
  bundle.demangledCache.set(cacheKey, out ?? null)
  return out ?? null
}

function resolveAotLocation(
  bundle: SourceMapBundle,
  url: string,
  line1: number,
  col1: number,
  fnName: string,
): { url: string; line: number; column: number; name?: string } | null {
  if (!url) return null
  const match = /one-native-aot\/([a-f0-9]{64}\.[a-z.]+)$/.exec(url)
  const fileKey = match ? match[1]! : basename(url)
  const map = getDecodedMap(bundle, fileKey)
  if (!map) return null
  const demangled = demangleAotSymbol(bundle, fileKey, fnName)
  if (line1 > 0) {
    const resolved = map.position(line1 - 1, Math.max(0, col1 - 1))
    if (resolved) {
      return {
        url: resolved.source,
        line: resolved.line + 1,
        column: resolved.column + 1,
        name: demangled?.name ?? resolved.name,
      }
    }
  }
  const fallbackSource = demangled?.source ?? map.firstSource
  if (!fallbackSource) return null
  return {
    url: fallbackSource,
    line: demangled?.line ?? -1,
    column: -1,
    name: demangled?.name,
  }
}

function symbolicateCpuProfile(cpuProfilePath: string, bundle: SourceMapBundle): void {
  if (!Object.keys(bundle.rawMaps).length || !existsSync(cpuProfilePath)) return
  const parsed: unknown = JSON.parse(readFileSync(cpuProfilePath, 'utf8'))
  if (!parsed || typeof parsed !== 'object') return
  const nodes = Reflect.get(parsed, 'nodes')
  if (!Array.isArray(nodes)) return
  let changed = false
  for (const node of nodes) {
    if (!node || typeof node !== 'object') continue
    const frame = Reflect.get(node, 'callFrame')
    if (!frame || typeof frame !== 'object') continue
    const url = Reflect.get(frame, 'url')
    const lineNumber = Reflect.get(frame, 'lineNumber')
    const columnNumber = Reflect.get(frame, 'columnNumber')
    const fnName = Reflect.get(frame, 'functionName')
    if (typeof url !== 'string' || !url) continue
    const resolved = resolveAotLocation(
      bundle,
      url,
      typeof lineNumber === 'number' && lineNumber >= 0 ? lineNumber + 1 : -1,
      typeof columnNumber === 'number' && columnNumber >= 0 ? columnNumber + 1 : 1,
      typeof fnName === 'string' ? fnName : '',
    )
    if (!resolved) continue
    Reflect.set(frame, 'url', resolved.url)
    if (resolved.line > 0) Reflect.set(frame, 'lineNumber', resolved.line - 1)
    if (resolved.column > 0) Reflect.set(frame, 'columnNumber', resolved.column - 1)
    if (
      resolved.name &&
      (!fnName || fnName === '(anonymous)' || fnName !== resolved.name)
    ) {
      Reflect.set(frame, 'functionName', resolved.name)
    }
    changed = true
  }
  if (changed) writeFileSync(cpuProfilePath, JSON.stringify(parsed))
}

function symbolicateTrace(tracePath: string, bundle: SourceMapBundle): void {
  if (!bundle.declByName.size || !existsSync(tracePath)) return
  const parsed: unknown = JSON.parse(readFileSync(tracePath, 'utf8'))
  if (!parsed || typeof parsed !== 'object') return
  const events = Reflect.get(parsed, 'traceEvents')
  if (!Array.isArray(events)) return
  let changed = false
  for (const ev of events) {
    if (!ev || typeof ev !== 'object') continue
    if (ev.cat === 'react' && ev.name === 'ReactCommit' && isRecord(ev.args)) {
      if (symbolicateReactNames(ev.args.components, bundle)) changed = true
      continue
    }
    if (Reflect.get(ev, 'cat') !== 'js.sample') continue
    const name = Reflect.get(ev, 'name')
    if (typeof name !== 'string' || !name || name.startsWith('(')) continue
    const demangled = demangleAotSymbol(bundle, undefined, name)
    if (demangled?.name && demangled.name !== name) {
      Reflect.set(ev, 'name', demangled.name)
      changed = true
    }
  }
  if (changed) writeFileSync(tracePath, JSON.stringify(parsed))
}

type ProfileLocation = Pick<NativeProfileFunction, 'name' | 'url' | 'line' | 'column'>

function symbolicateFnList(list: ProfileLocation[], bundle: SourceMapBundle): void {
  for (const entry of list) {
    const resolved = resolveAotLocation(
      bundle,
      entry.url,
      entry.line,
      entry.column,
      entry.name,
    )
    if (!resolved) continue
    entry.url = resolved.url
    if (resolved.line > 0) entry.line = resolved.line
    if (resolved.column > 0) entry.column = resolved.column
    if (resolved.name) entry.name = resolved.name
  }
}

function symbolicateReport(report: NativeProfileReport, bundle: SourceMapBundle): void {
  if (Object.keys(bundle.rawMaps).length) {
    symbolicateFnList(report.topJsFunctions, bundle)
    if (report.topJsCallers) symbolicateFnList(report.topJsCallers, bundle)
    if (report.topInterpretedJsFunctions)
      symbolicateFnList(report.topInterpretedJsFunctions, bundle)
    symbolicateReactNames(report.topReactComponents, bundle)
    symbolicateWorkRenders(report.workWindows, bundle)
  }
  if (report.executableUUID)
    symbolicateNativeFrames([report], bundle, report.executableUUID)
}

function componentLabel(name: string, bundle: SourceMapBundle) {
  const demangled = demangleAotSymbol(bundle, undefined, name)
  if (!demangled) return name
  const file = demangled.source && basename(demangled.source)
  const location = file && (demangled.line ? `${file}:${demangled.line}` : file)
  return location ? `${demangled.name ?? name} (${location})` : (demangled.name ?? name)
}

function symbolicateWorkRenders(windows: unknown, bundle: SourceMapBundle) {
  const names = new Map<string, string>()
  for (const window of records(windows)) {
    if (!isRecord(window.renderCounts)) continue
    const counts: Record<string, number> = Object.create(null)
    for (const [key, count] of Object.entries(window.renderCounts)) {
      if (typeof count !== 'number' || !Number.isFinite(count)) continue
      const split = key.indexOf(' · ')
      const original = split < 0 ? key : key.slice(0, split)
      const name = names.get(original) ?? componentLabel(original, bundle)
      names.set(original, name)
      const label = split < 0 ? name : name + key.slice(split)
      counts[label] = (counts[label] ?? 0) + count
    }
    window.renderCounts = counts
  }
}

function symbolicateReactNames(components: unknown, bundle: SourceMapBundle): boolean {
  let changed = false
  for (const comp of records(components)) {
    if (typeof comp.name === 'string') {
      const label = componentLabel(comp.name, bundle)
      if (label !== comp.name) {
        comp.name = label
        changed = true
      }
    }
    if (isRecord(comp.reparented)) {
      for (const key of ['previousParent', 'nextParent'] as const) {
        const value = comp.reparented[key]
        if (typeof value !== 'string' || !value || value === 'Root') continue
        const label = componentLabel(value, bundle)
        if (label !== value) {
          comp.reparented[key] = label
          changed = true
        }
      }
    }
  }
  return changed
}

export function analyzeReactTrace(tracePath: string): {
  reparentedSubtrees: NativeProfileReparent[]
  heaviestReactCommits: NativeProfileCommitSummary[]
  reactBreakdown: NativeProfileReactBreakdown | undefined
} {
  if (!existsSync(tracePath)) {
    return { reparentedSubtrees: [], heaviestReactCommits: [], reactBreakdown: undefined }
  }
  const parsed: unknown = JSON.parse(readFileSync(tracePath, 'utf8'))
  if (!isRecord(parsed) || !Array.isArray(parsed.traceEvents)) {
    return { reparentedSubtrees: [], heaviestReactCommits: [], reactBreakdown: undefined }
  }
  const byName = new Map<string, NativeProfileReparent>()
  const commits: NativeProfileCommitSummary[] = []
  const byTrigger = new Map<string, { renders: number; ms: number }>()
  for (const ev of parsed.traceEvents) {
    if (!isRecord(ev) || ev.cat !== 'react' || ev.name !== 'ReactCommit') continue
    if (!isRecord(ev.args)) continue
    const comps = records(ev.args.components)
    let renderCount = 0
    let hasUrgent = false
    let hasDefault = false
    let hasTransition = false
    let rootTrigger: NativeProfileCommitSummary['rootTrigger'] = null
    let fallbackTrigger: NativeProfileCommitSummary['rootTrigger'] = null
    const rankedComps: { name: string; ms: number; count: number }[] = []

    for (const comp of comps) {
      const name = asStr(comp.name)
      const count = asNum(comp.count) || 1
      const compMs = asNum(comp.durationMs)
      renderCount += count
      if (name) rankedComps.push({ name, ms: compMs, count })

      for (const sample of records(comp.samples)) {
        const lane = asStr(sample.lane)
        if (lane === 'Urgent') hasUrgent = true
        else if (lane === 'Default') hasDefault = true
        else if (lane === 'Transition') hasTransition = true
        const trigger = asStr(sample.trigger) || 'update'
        const hook = asStr(sample.hook)
        const sampleMs = asNum(sample.ms)
        const bucket = byTrigger.get(trigger)
        if (bucket) {
          bucket.renders += 1
          bucket.ms += sampleMs
        } else {
          byTrigger.set(trigger, { renders: 1, ms: sampleMs })
        }
        if (name && !rootTrigger && trigger !== 'parent') {
          rootTrigger = {
            component: name,
            ...(hook ? { hook } : {}),
            ...(trigger ? { trigger } : {}),
          }
        } else if (name && !fallbackTrigger) {
          fallbackTrigger = {
            component: name,
            ...(hook ? { hook } : {}),
            ...(trigger ? { trigger } : {}),
          }
        }
      }

      if (name && isRecord(comp.reparented)) {
        const repCount = asNum(comp.reparented.count) || 1
        const maxSubtree = asNum(comp.reparented.maxSubtree) || 1
        const keyChanged = Boolean(comp.reparented.keyChanged)
        const previousParent = asStr(comp.reparented.previousParent)
        const nextParent = asStr(comp.reparented.nextParent)
        const current = byName.get(name)
        if (!current) {
          byName.set(name, {
            name,
            commits: 1,
            count: repCount,
            maxSubtree,
            keyChanged,
            previousParent,
            nextParent,
          })
        } else {
          const replaceMeta = maxSubtree > current.maxSubtree
          current.commits += 1
          current.count += repCount
          current.maxSubtree = Math.max(current.maxSubtree, maxSubtree)
          current.keyChanged = current.keyChanged || keyChanged
          if (replaceMeta) {
            current.previousParent = previousParent
            current.nextParent = nextParent
          }
        }
      }
    }

    rankedComps.sort((a, b) => b.ms - a.ms || b.count - a.count)
    commits.push({
      commit: asNum(ev.args.commit),
      atMs: Math.round((asNum(ev.ts) / 1000) * 10) / 10,
      durationMs: Math.round((asNum(ev.dur) / 1000) * 100) / 100,
      flushMs: Math.round(asNum(ev.args.flushMs) * 100) / 100,
      interaction: ev.args.interactionAtCommit === true,
      lane: hasUrgent
        ? 'Urgent'
        : hasDefault
          ? 'Default'
          : hasTransition
            ? 'Transition'
            : '',
      componentCount: comps.length,
      renderCount,
      rootTrigger:
        rootTrigger ??
        fallbackTrigger ??
        (rankedComps[0] ? { component: rankedComps[0].name } : null),
      topComponents: rankedComps.slice(0, 3).map((c) => c.name),
    })
  }
  const reparentedSubtrees = [...byName.values()].sort(
    (a, b) => b.maxSubtree * b.count - a.maxSubtree * a.count || b.commits - a.commits,
  )
  const heaviestReactCommits = commits
    .sort((a, b) => b.durationMs - a.durationMs || b.flushMs - a.flushMs)
    .slice(0, 5)
  const reactBreakdown: NativeProfileReactBreakdown | undefined = byTrigger.size
    ? Object.fromEntries(
        [...byTrigger.entries()]
          .sort((a, b) => b[1].renders - a[1].renders)
          .map(([k, v]) => [k, { renders: v.renders, ms: Math.round(v.ms * 100) / 100 }]),
      )
    : undefined
  return { reparentedSubtrees, heaviestReactCommits, reactBreakdown }
}

// the device names an app frame it has no symbol for as image`0x<offset of the function start>.
const rawNativeFrame = /^([^`]+)`0x([0-9a-f]+)$/
const aotFrame = /^(\S+) (\S*one-native-aot\/[a-f0-9]{64}\.[a-z.]+):(\d+)/
const bridgeFrame =
  /PeachJSC|JscRuntime|facebook::jsi::|margelo::nitro::|JSObjectCallAsFunction|JSObjectMakeFunction|bridge_watch/
const engineFrame = /`(?:JSC::|WTF::|llint_|jsc_llint|bmalloc)/

type NativeLayer = 'JS' | 'Bridge' | 'Native'

// names the app image's frames for one executable UUID: compiled javascript through the
// source map's compiled frame table, everything else through atos and the matching dSYM.
class AppImageSymbols {
  private readonly names = new Map<number, string>()
  private readonly pending = new Set<number>()
  private constructor(
    private readonly bundle: SourceMapBundle,
    private readonly image: string,
    private readonly dwarf: string | undefined,
  ) {}

  get hasDsym(): boolean {
    return this.dwarf !== undefined
  }

  // the executable is the image that owns main, so its compiled javascript resolves without a dSYM.
  static load(
    bundle: SourceMapBundle,
    uuid: string,
    frames: string[],
    directories: string[],
    warn: boolean,
  ): AppImageSymbols {
    const dwarf = findDsymBinary([bundle.directory, ...directories], uuid)
    if (!dwarf && warn)
      console.error(`no dSYM found for ${uuid}; native app frames keep their offsets`)
    const image = dwarf
      ? basename(dwarf)
      : (frames.find((frame) => frame.endsWith('`main'))?.slice(0, -'`main'.length) ?? '')
    return new AppImageSymbols(bundle, image, dwarf)
  }

  want(frame: string): void {
    const offset = this.offset(frame)
    if (offset === undefined || this.compiled(offset) || this.names.has(offset)) return
    this.pending.add(offset)
  }

  resolve(): void {
    if (!this.dwarf || !this.pending.size) return
    const offsets = [...this.pending]
    this.pending.clear()
    const lines = execFileSync(
      'xcrun',
      ['atos', '-o', this.dwarf, '-arch', 'arm64', '-offset'],
      {
        input: offsets.map((offset) => `0x${offset.toString(16)}`).join('\n'),
        encoding: 'utf8',
        maxBuffer: 64 * 1024 * 1024,
        windowsHide: true,
      },
    ).split('\n')
    offsets.forEach((offset, i) => {
      const match = /^(.*?) \(in [^)]+\)(?: \+ \d+)?(?: \((.+)\))?$/.exec(lines[i] ?? '')
      if (match?.[1] && !match[1].startsWith('0x'))
        this.names.set(
          offset,
          `${this.image}\`${match[1]}${match[2] ? ` (${match[2]})` : ''}`,
        )
    })
  }

  name(frame: string): { layer: NativeLayer; name: string } {
    const offset = this.offset(frame)
    let name = frame
    if (offset !== undefined) {
      const entry = this.compiled(offset)
      const js = entry && aotFrame.exec(entry.name)
      if (js) {
        const location = resolveAotLocation(this.bundle, js[2]!, Number(js[3]), 1, js[1]!)
        const fn = location?.name ?? js[1]!
        const source = location ? formatLocation(location.url, location.line) : ''
        return { layer: 'JS', name: source ? `${fn} (${source})` : fn }
      }
      if (entry?.name.includes(' /$bun/js/')) return { layer: 'JS', name: entry.name }
      name = entry ? `${this.image}\`${entry.name}` : (this.names.get(offset) ?? frame)
    }
    if (bridgeFrame.test(name)) return { layer: 'Bridge', name }
    return { layer: engineFrame.test(name) ? 'JS' : 'Native', name }
  }

  private offset(frame: string): number | undefined {
    const match = rawNativeFrame.exec(frame)
    return match && match[1] === this.image ? Number.parseInt(match[2]!, 16) : undefined
  }

  private compiled(offset: number) {
    const { compiled, compiledEnd } = this.bundle
    if (!compiled.length || offset < compiled[0]!.offset || offset >= compiledEnd) return
    let low = 0
    let high = compiled.length - 1
    while (low < high) {
      const mid = (low + high + 1) >> 1
      if (compiled[mid]!.offset <= offset) low = mid
      else high = mid - 1
    }
    return compiled[low]
  }
}

// the build keeps OneNativeSymbols-<uuid>.dSYM beside its source map; spotlight finds a dSYM
// that was moved or archived anywhere else.
function findDsymBinary(directories: string[], uuid: string): string | undefined {
  if (process.platform !== 'darwin' || !profileUUID.test(uuid)) return
  const bundles = (function* () {
    for (const dir of new Set(directories.filter(Boolean))) {
      yield join(dir, `OneNativeSymbols-${uuid}.dSYM`)
      const archives = join(dir, 'dSYMs')
      if (existsSync(archives))
        for (const bundle of readdirSync(archives))
          if (bundle.endsWith('.dSYM')) yield join(archives, bundle)
    }
    const indexed = spawnSync('mdfind', [`com_apple_xcode_dsym_uuids == '${uuid}'`], {
      encoding: 'utf8',
      windowsHide: true,
    })
    yield* indexed.stdout?.split('\n').filter(Boolean) ?? []
  })()
  for (const bundle of bundles) {
    const dwarfDirectory = join(bundle, 'Contents/Resources/DWARF')
    if (!bundle || !existsSync(dwarfDirectory)) continue
    for (const name of readdirSync(dwarfDirectory)) {
      const binary = join(dwarfDirectory, name)
      const uuids = spawnSync('xcrun', ['dwarfdump', '--uuid', binary], {
        encoding: 'utf8',
        windowsHide: true,
      }).stdout
      if (uuids?.toUpperCase().includes(`UUID: ${uuid.toUpperCase()} (ARM64)`))
        return binary
    }
  }
}

// every native frame list a report or snapshot carries, renamed in place. worstStall and
// slowBridgeCalls trade their leaf-first nativeStack for one stack read from the root down,
// each frame tagged with the layer it runs in.
function nativeFrameLists(report: Record<string, unknown>) {
  const entries = ['topNativeSelf', 'topNativeInclusive', 'topNativeStacks'].flatMap(
    (key) => {
      const list = report[key]
      return Array.isArray(list) ? list.filter(isRecord) : []
    },
  )
  const stacks = [
    report.worstStall,
    ...records(report.spans).map((span) => span.worstStall),
    ...(Array.isArray(report.slowBridgeCalls) ? report.slowBridgeCalls : []),
  ].filter(isRecord)
  const framesOf = (row: Record<string, unknown>) =>
    Array.isArray(row.nativeStack)
      ? row.nativeStack.filter((frame): frame is string => typeof frame === 'string')
      : []
  return {
    frames: [
      ...entries.flatMap((entry) =>
        typeof entry.name === 'string' ? entry.name.split(' > ') : [],
      ),
      ...stacks.flatMap(framesOf),
    ],
    rename(symbols: AppImageSymbols) {
      for (const entry of entries) {
        if (typeof entry.name !== 'string') continue
        entry.name = entry.name
          .split(' > ')
          .map((frame) => symbols.name(frame).name)
          .join(' > ')
      }
      for (const key of ['topNativeSelf', 'topNativeStacks'] as const) {
        const list = report[key]
        if (!Array.isArray(list)) continue
        const merged = new Map<string, number>()
        for (const row of list) {
          if (!isRecord(row) || typeof row.name !== 'string') continue
          merged.set(row.name, (merged.get(row.name) ?? 0) + asNum(row.samples))
        }
        report[key] = [...merged.entries()]
          .sort((a, b) => b[1] - a[1] || a[0].localeCompare(b[0]))
          .map(([name, samples]) => ({ name, samples }))
      }
      for (const row of stacks) {
        if (!Array.isArray(row.nativeStack)) continue
        row.stack = framesOf(row)
          .reverse()
          .map((frame) => {
            const { layer, name } = symbols.name(frame)
            return `${layer}: ${name}`
          })
        delete row.nativeStack
      }
    },
  }
}

function symbolicateNativeFrames(
  reports: Record<string, unknown>[],
  bundle: SourceMapBundle,
  uuid: string,
  directories: string[] = [],
  warn = true,
) {
  const lists = reports.map(nativeFrameLists)
  const symbols = AppImageSymbols.load(
    bundle,
    uuid,
    lists.flatMap((list) => list.frames),
    directories,
    warn,
  )
  for (const list of lists) for (const frame of list.frames) symbols.want(frame)
  symbols.resolve()
  for (const list of lists) list.rename(symbols)
  return symbols.hasDsym
}

export const profileUUID = /^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$/i

export function symbolicateDiagnosticReports(
  reports: NativeProfileReport[],
  uuid: string,
  sourceMaps: string | undefined,
  directories: string[],
) {
  const maps = loadSourceMapsBundle(sourceMaps, uuid)
  if (Object.keys(maps.rawMaps).length)
    for (const report of reports) symbolicateWorkRenders(report.workWindows, maps)
  const stacks = reports.map(({ worstStall, slowBridgeCalls, spans }) => ({
    worstStall,
    slowBridgeCalls,
    spans,
  }))
  return symbolicateNativeFrames(stacks, maps, uuid, directories, false)
}

function symbolicateTelemetry(
  input: string,
  mapsPath: string,
  filter: SpanFilter,
): string {
  const mapDirectory = statSync(mapsPath).isDirectory()
  const snapshots: Record<string, unknown>[] = []
  const byUUID = new Map<string, Record<string, unknown>[]>()
  const filterSpans = filter.kinds.length > 0 || filter.route || filter.target
  for (const row of telemetryEvents(input)) {
    const snapshot = isRecord(row.details) ? row.details : row
    const { executableUUID, topJsFunctions, topReactComponents } = snapshot
    if (
      typeof executableUUID !== 'string' ||
      !profileUUID.test(executableUUID) ||
      !Array.isArray(topJsFunctions) ||
      !Array.isArray(topReactComponents)
    )
      continue

    if (filterSpans) {
      const spans = records(snapshot.spans).filter(
        (span) => spanGroupKey(span, filter) !== undefined,
      )
      if (!spans.length) continue
      snapshot.spans = spans
    }
    snapshots.push(row)
    const reports = byUUID.get(executableUUID)
    if (reports) reports.push(snapshot)
    else byUUID.set(executableUUID, [snapshot])
  }
  if (!snapshots.length && !filterSpans)
    throw new Error(`No profiler telemetry snapshots in ${input}`)

  const toLocations = (list: unknown): ProfileLocation[] =>
    Array.isArray(list)
      ? list.filter(
          (entry: unknown): entry is ProfileLocation =>
            isRecord(entry) &&
            typeof entry.name === 'string' &&
            typeof entry.url === 'string' &&
            typeof entry.line === 'number' &&
            typeof entry.column === 'number',
        )
      : []
  for (const [uuid, reports] of byUUID) {
    const expected = `OneJavaScriptSourceMaps-${uuid}.json`
    const mapFile = mapDirectory ? join(mapsPath, expected) : mapsPath
    if (basename(mapFile) !== expected || !existsSync(mapFile)) {
      if (!mapDirectory) throw new Error(`Missing exact source map ${expected}`)
      console.error(`Missing ${expected}; leaving its telemetry unsymbolicated`)
      continue
    }
    const bundle = loadSourceMapsBundle(mapFile, uuid)
    if (!Object.keys(bundle.rawMaps).length)
      throw new Error(`No source maps in ${mapFile}`)
    for (const snapshot of reports) {
      const jsFunctions = toLocations(snapshot.topJsFunctions)
      const interpretedJsFunctions = toLocations(snapshot.topInterpretedJsFunctions)
      symbolicateWorkRenders(snapshot.workWindows, bundle)
      const components = records(snapshot.topReactComponents).filter(
        (entry): entry is { name: string } => typeof entry.name === 'string',
      )
      symbolicateFnList(jsFunctions, bundle)
      if (interpretedJsFunctions.length) symbolicateFnList(interpretedJsFunctions, bundle)
      symbolicateReactNames(components, bundle)
    }
    symbolicateNativeFrames(reports, bundle, uuid)
  }
  return `${JSON.stringify(snapshots, null, 2)}\n`
}

function detectSimulatorBundleId(udid: string): string {
  const running = runningSimulatorApps(udid)
  if (running.length === 1) return running[0]!
  if (running.length > 1) {
    throw new Error(
      `Multiple user apps are running on simulator ${udid}: ${running.join(', ')}. Pass --bundle-id <id>.`,
    )
  }
  throw new Error(
    `No running user app found on simulator ${udid}. Launch your app or pass --bundle-id <id>.`,
  )
}

export function runningSimulatorApps(udid: string): string[] {
  const list = execFileSync('xcrun', ['simctl', 'spawn', udid, 'launchctl', 'list'], {
    encoding: 'utf8',
    windowsHide: true,
  })
  const running: string[] = []
  for (const line of list.split('\n')) {
    const match = /^\s*(\d+)\s+\S+\s+UIKitApplication:([^[]+)\[/.exec(line)
    if (!match) continue
    const id = match[2]!.trim()
    if (!id.startsWith('com.apple.')) running.push(id)
  }
  return running
}

function simContainer(udid: string, bundleId: string): string {
  return execFileSync('xcrun', ['simctl', 'get_app_container', udid, bundleId, 'data'], {
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
}

async function waitForFile(path: string, timeoutMs: number): Promise<string> {
  const deadline = Date.now() + timeoutMs
  while (Date.now() < deadline) {
    if (existsSync(path)) {
      const content = readFileSync(path, 'utf8')
      if (content.trim().startsWith('{')) return content
    }
    await new Promise((r) => setTimeout(r, 150))
  }
  throw new Error(`Timed out after ${timeoutMs}ms waiting for profiler result at ${path}`)
}

export async function requestSimulatorProfile(
  udid: string,
  bundleId: string,
  payload: { id: string; action: string } & Record<string, unknown>,
  timeoutMs: number,
): Promise<string> {
  const profilerDir = join(
    simContainer(udid, bundleId),
    'Library/Application Support/OneProfiler',
  )
  mkdirSync(profilerDir, { recursive: true })
  const resultFile = join(profilerDir, `result-${payload.id}.json`)
  const pendingFile = join(profilerDir, `command-${payload.id}.tmp`)
  try {
    writeFileSync(pendingFile, JSON.stringify(payload), { mode: 0o600 })
    renameSync(pendingFile, join(profilerDir, 'command.json'))
    execFileSync(
      'xcrun',
      ['simctl', 'notify_post', udid, `dev.one.profiler.command.${bundleId}`],
      { windowsHide: true },
    )
    return await waitForFile(resultFile, timeoutMs)
  } finally {
    rmSync(pendingFile, { force: true })
    rmSync(resultFile, { force: true })
  }
}

export function classifyKnownStall(frames: readonly string[]): string | undefined {
  if (
    frames.some((f) => /PeachProfilerStop|handleAgentCommand|writeJsonAtomic/.test(f))
  ) {
    return 'profiler-stop teardown'
  }
  const hasKeyboardInit = frames.some((f) =>
    /UIKeyboardImpl (?:initWithFrame|sharedInstance)|TextInputUILibrary|KeyboardArbiter/.test(
      f,
    ),
  )
  const hasSimulatorColdInit = frames.some((f) =>
    /_sl_dlopen|dlopen|dyld4::|BKSHIDKeyboardService|UIKeyboardInputModeController/.test(
      f,
    ),
  )
  if (hasKeyboardInit && hasSimulatorColdInit) {
    return 'simulator-only cold keyboard init — not paid on physical iOS devices'
  }
  return undefined
}

function formatLocation(url: string, line: number): string {
  if (!url) return ''
  const parts = url.split('/')
  const short = parts.length > 2 ? parts.slice(-2).join('/') : url
  return line > 0 ? `${short}:${line}` : short
}

function printSummary(
  report: NativeProfileReport,
  outFiles: { cpuprofile: string; trace: string; summary: string },
  filter: SpanFilter,
): void {
  console.log(
    `One Profiler: ${report.bundleId || 'app'} (build ${report.build}, route ${report.route})`,
  )
  console.log(
    `  duration: ${report.durationMs.toFixed(1)} ms | fps: ${report.fps.toFixed(1)} (${report.frames} frames, ${report.droppedFrames} dropped, longest ${report.longestFrameMs.toFixed(1)} ms)`,
  )
  console.log(
    `  main thread busy: ${report.mainThreadBusyMs.toFixed(1)} ms (${report.mainThreadBusyPct.toFixed(1)}%) | JS ${report.jsMs.toFixed(1)} ms | Native ${report.nativeMs.toFixed(1)} ms`,
  )
  console.log(
    `\n${formatWork(summarizeWork([{ workWindows: report.workWindows, build: report.build, executableUUID: report.executableUUID }], filter)).join('\n')}`,
  )

  const phaseRows = Object.entries(report.phases)
    .filter(([, ms]) => ms > 0.05)
    .sort((a, b) => b[1] - a[1])
  if (phaseRows.length) {
    console.log('\nTop native & runtime phases:')
    const denom = Math.max(1, report.mainThreadBusyMs)
    for (const [name, ms] of phaseRows.slice(0, 10)) {
      const pct = ((ms / denom) * 100).toFixed(1)
      console.log(
        `  ${name.padEnd(16)} ${ms.toFixed(1).padStart(8)} ms  (${pct.padStart(5)}%)`,
      )
    }
  }

  const formatTier = (fn: NativeProfileFunction): string => {
    if (!fn.tier) return ''
    return fn.builtin ? ` [${fn.tier}:builtin]` : ` [${fn.tier}]`
  }

  if (report.jsTiers) {
    const t = report.jsTiers
    const total =
      t.aot + t.interpreter + t.jit + t.host + t.native + t.regexp + t.wasm + t.unknown
    if (total > 0) {
      const pct = (n: number) => `${((n / total) * 100).toFixed(1)}%`
      const parts = [
        `aot ${t.aot} (${pct(t.aot)})`,
        `interpreter ${t.interpreter} (${pct(t.interpreter)}${t.interpreterBuiltin ? `, ${t.interpreterBuiltin} builtin` : ''})`,
        `host ${t.host} (${pct(t.host)})`,
        `native ${t.native} (${pct(t.native)})`,
      ]
      if (t.jit) parts.push(`jit ${t.jit} (${pct(t.jit)})`)
      if (t.regexp) parts.push(`regexp ${t.regexp} (${pct(t.regexp)})`)
      if (t.wasm) parts.push(`wasm ${t.wasm} (${pct(t.wasm)})`)
      if (t.unknown) parts.push(`unknown ${t.unknown} (${pct(t.unknown)})`)
      console.log(`\nJS execution tiers (${total} leaf samples): ${parts.join(' | ')}`)
    }
  }

  if (report.topJsFunctions.length) {
    console.log(`\nTop JS functions by self time (${report.jsSamples} samples):`)
    for (const fn of report.topJsFunctions.slice(0, 15)) {
      const loc = formatLocation(fn.url, fn.line)
      console.log(
        `  ${fn.selfMs.toFixed(1).padStart(7)} ms self (${fn.selfPct.toFixed(1).padStart(5)}%) | ${fn.totalMs.toFixed(1).padStart(7)} ms total | ${fn.name}${formatTier(fn)}${loc ? `  (${loc})` : ''}`,
      )
    }
  } else {
    console.log(`\nTop JS functions: none (${report.jsSamples} samples)`)
  }

  if (report.topInterpretedJsFunctions && report.topInterpretedJsFunctions.length) {
    const interpLeaf = report.jsTiers?.interpreter ?? 0
    console.log(
      `\nTop interpreted JS functions (${interpLeaf} leaf samples of ${report.jsSamples} total):`,
    )
    for (const fn of report.topInterpretedJsFunctions.slice(0, 15)) {
      const loc = formatLocation(fn.url, fn.line)
      const interpShare =
        interpLeaf > 0
          ? ` (${((fn.selfSamples / interpLeaf) * 100).toFixed(1)}% interp)`
          : ''
      console.log(
        `  ${String(fn.selfSamples).padStart(4)} self${interpShare} | ${String(fn.totalSamples).padStart(4)} total | ${fn.name}${fn.builtin ? ' [builtin]' : ''}${loc ? `  (${loc})` : ''}`,
      )
    }
  }

  if (report.topJsCallers && report.topJsCallers.length) {
    console.log('\nTop JS callers by inclusive time:')
    for (const fn of report.topJsCallers.slice(0, 10)) {
      const loc = formatLocation(fn.url, fn.line)
      console.log(
        `  ${fn.totalMs.toFixed(1).padStart(7)} ms total (${String(fn.totalSamples).padStart(3)} samples) | ${fn.selfMs.toFixed(1).padStart(6)} ms self | ${fn.name}${formatTier(fn)}${loc ? `  (${loc})` : ''}`,
      )
    }
  }

  if (report.topReactComponents.length) {
    const breakdownParts = report.reactBreakdown
      ? Object.entries(report.reactBreakdown).map(
          ([trigger, stat]) => `${trigger} ${stat.renders} (${stat.ms.toFixed(1)} ms)`,
        )
      : []
    const breakdown = breakdownParts.length ? ` | ${breakdownParts.join(', ')}` : ''
    console.log(`\nTop React components (${report.reactCommits} commits${breakdown}):`)
    for (const comp of report.topReactComponents.slice(0, 10)) {
      const timing =
        comp.totalMs > 0 ? `${comp.totalMs.toFixed(1)} ms` : `${comp.renders} renders`
      console.log(
        `  ${comp.name.padEnd(36)} ${timing.padStart(12)}  (${comp.commits} commits)`,
      )
    }
  }

  if (report.heaviestReactCommits?.length) {
    console.log(
      `\nHeaviest React commits (top ${report.heaviestReactCommits.length} of ${report.reactCommits}):`,
    )
    for (const c of report.heaviestReactCommits) {
      const atSec = (c.atMs / 1000).toFixed(2)
      const lane = c.lane ? ` [${c.lane}]` : ''
      const flush = c.flushMs > 0 ? ` (flush ${c.flushMs.toFixed(1)} ms)` : ''
      const triggerParts = c.rootTrigger
        ? [c.rootTrigger.component, c.rootTrigger.hook, c.rootTrigger.trigger].filter(
            Boolean,
          )
        : []
      const trigger = triggerParts.length ? `  trigger: ${triggerParts.join(' · ')}` : ''
      console.log(
        `  #${String(c.commit).padEnd(4)} t=${atSec.padStart(5)}s  ${c.durationMs.toFixed(1).padStart(6)} ms${flush}${lane}  ${c.componentCount} comps (${c.renderCount} renders)${trigger}`,
      )
    }
  }

  if (report.reparentedSubtrees?.length) {
    console.log('\nReparented subtrees (unmount+remount in same commit):')
    for (const entry of report.reparentedSubtrees.slice(0, 10)) {
      const reason = entry.keyChanged
        ? `key changed (${entry.previousParent} -> ${entry.nextParent})`
        : `${entry.previousParent} -> ${entry.nextParent}`
      console.log(
        `  ${entry.name.padEnd(36)} ${String(entry.count).padStart(3)}x  subtree=${String(entry.maxSubtree).padEnd(4)}  ${reason}`,
      )
    }
  }

  const allFrames = (row: Record<string, unknown>) =>
    Array.isArray(row.stack)
      ? row.stack.map(String)
      : Array.isArray(row.nativeStack)
        ? [...row.nativeStack].reverse().map(String)
        : []
  const leafFrames = (row: Record<string, unknown>) =>
    allFrames(row)
      .slice(-8)
      .map((frame) => `      ${frame}`)
  const stall = report.worstStall
  if (stall) {
    const note = classifyKnownStall(allFrames(stall))
    const noteSuffix = note ? ` [${note}]` : ''
    console.log(
      `\nWorst stall (${report.turnsOver16ms} turns over 16 ms): ${asNum(stall.durationMs).toFixed(1)} ms in ${asStr(stall.phase)}, ${stall.idle === true ? 'idle' : 'during interaction'}${noteSuffix}`,
    )
    for (const line of leafFrames(stall)) console.log(line)
  }
  if (report.slowBridgeCalls.length) {
    console.log(`\nSlow bridge calls (${report.slowBridgeTotal} over 256 KB or 4 ms):`)
    const slowest = [...report.slowBridgeCalls]
      .sort((left, right) => asNum(right.durationMs) - asNum(left.durationMs))
      .slice(0, 5)
    for (const call of slowest) {
      console.log(
        `  ${asStr(call.op)}: ${(asNum(call.bytes) / 1024).toFixed(0)} KB in ${asNum(call.durationMs).toFixed(1)} ms`,
      )
      for (const line of leafFrames(call)) console.log(line)
    }
  }
  if (report.budget) {
    const state = (name: string, value: unknown) => {
      const row = isRecord(value) ? value : {}
      return `  ${name} ${asNum(row.seconds).toFixed(1)} s: ${asNum(row.busyMsPerSec).toFixed(1)} ms/s busy, ${asNum(row.droppedFrames)} dropped, ${asNum(row.commitsPerSec).toFixed(1)} commits/s`
    }
    console.log('\nIdle vs interaction:')
    console.log(state('Idle', report.budget.idle))
    console.log(state('Interaction', report.budget.interaction))
    for (const alarm of records(report.budget.alarms))
      console.log(`  ${asStr(alarm.title)}: ${asStr(alarm.detail)}`)
  }

  printSpanGroups(groupSpans(report.spans, filter))
  printLargestInteractionGaps(
    report.spans.map((span) => ({ span, executableUUID: report.executableUUID })),
    filter,
  )

  console.log('\nArtifacts:')
  console.log(`  cpuprofile: ${outFiles.cpuprofile}`)
  console.log(`  trace:      ${outFiles.trace}`)
  console.log(`  summary:    ${outFiles.summary}`)
}

type SpanFilter = { kinds: string[]; route?: string; target?: string }

type SpanGroup = {
  kind: string
  target: string
  spans: number
  durationMs: number
  fpsP50: number
  fpsP95: number
  droppedFrames: number
  longestFrameMs: number
  worstStall: { durationMs: number; phase: string; route: string } | null
}

// the value that share of spans reached or beat, so fps p95 is the slow tail
function percentileFloor(sorted: number[], share: number): number {
  return sorted[Math.min(sorted.length - 1, Math.ceil(share * sorted.length) - 1)] ?? 0
}

function spanGroupKey(
  span: Record<string, unknown>,
  filter: SpanFilter,
): string | undefined {
  const kind = asStr(span.kind)
  const route = asStr(span.route)
  const target = kind === 'idle' ? route : asStr(span.target) || route
  if (filter.kinds.length && !filter.kinds.includes(kind)) return
  if (filter.route && !route.includes(filter.route)) return
  if (filter.target && !target.includes(filter.target)) return
  return `${kind}\u0000${target}`
}

// groups interaction spans by kind and target; idle windows group by route
function groupSpans(spans: Record<string, unknown>[], filter: SpanFilter): SpanGroup[] {
  const groups = new Map<string, Record<string, unknown>[]>()
  for (const span of spans) {
    const key = spanGroupKey(span, filter)
    if (key === undefined) continue
    const group = groups.get(key)
    if (group) group.push(span)
    else groups.set(key, [span])
  }
  return [...groups.entries()]
    .map(([key, rows]) => {
      const [kind = '', target = ''] = key.split('\u0000')
      const fps: number[] = []
      let durationMs = 0
      let droppedFrames = 0
      let longestFrameMs = 0
      let worstStall: SpanGroup['worstStall'] = null
      for (const row of rows) {
        fps.push(asNum(row.fps))
        durationMs += asNum(row.durationMs)
        droppedFrames += asNum(row.droppedFrames)
        longestFrameMs = Math.max(longestFrameMs, asNum(row.longestFrameMs))
        const stall = isRecord(row.worstStall) ? row.worstStall : null
        if (stall && asNum(stall.durationMs) > (worstStall?.durationMs ?? 0))
          worstStall = {
            durationMs: asNum(stall.durationMs),
            phase: asStr(stall.phase),
            route: asStr(row.route),
          }
      }
      fps.sort((left, right) => right - left)
      return {
        kind,
        target,
        spans: rows.length,
        durationMs,
        fpsP50: percentileFloor(fps, 0.5),
        fpsP95: percentileFloor(fps, 0.95),
        droppedFrames,
        longestFrameMs,
        worstStall,
      }
    })
    .sort((a, b) => a.kind.localeCompare(b.kind) || b.durationMs - a.durationMs)
}

function printSpanGroups(groups: SpanGroup[]): void {
  if (!groups.length) {
    console.log('\nInteractions: none')
    return
  }
  console.log('\nInteractions (fps p95 is the rate 95% of spans reached):')
  for (const group of groups) {
    const stall = group.worstStall
      ? ` | worst stall ${group.worstStall.durationMs.toFixed(1)} ms ${group.worstStall.phase}`
      : ''
    console.log(
      `  ${group.kind.padEnd(8)} ${group.target.padEnd(32)} ${String(group.spans).padStart(4)}x ${(group.durationMs / 1000).toFixed(1).padStart(6)} s | fps p50 ${group.fpsP50.toFixed(1).padStart(5)} p95 ${group.fpsP95.toFixed(1).padStart(5)} | ${group.droppedFrames} dropped | longest ${group.longestFrameMs.toFixed(1)} ms${stall}`,
    )
  }
}

function printLargestInteractionGaps(
  spans: readonly { span: Record<string, unknown>; executableUUID?: string }[],
  filter: SpanFilter,
): void {
  const worst = spans
    .filter(
      ({ span }) =>
        asStr(span.kind) !== 'idle' &&
        asNum(span.droppedFrames) > 0 &&
        asNum(span.longestFrameMs) > 0 &&
        spanGroupKey(span, filter) !== undefined,
    )
    .sort((a, b) => asNum(b.span.longestFrameMs) - asNum(a.span.longestFrameMs))
    .slice(0, 5)
  if (!worst.length) return
  console.log('\nLargest interaction frame gaps (timestamps are span starts)')
  for (const { span, executableUUID } of worst) {
    const when = new Date(asNum(span.startWallMs))
    const time = when.getTime() > 0 ? when.toISOString() : 'time unavailable'
    const target = asStr(span.target)
    const route = asStr(span.route)
    const stall = isRecord(span.worstStall) ? span.worstStall : undefined
    const longestTurn = asNum(stall?.durationMs)
    const turn =
      longestTurn > 0
        ? ` | longest turn in span ${longestTurn.toFixed(1)} ms ${asStr(stall?.phase)}`
        : ''
    const image =
      executableUUID && profileUUID.test(executableUUID)
        ? ` | image ${executableUUID}`
        : ''
    console.log(
      `  ${time} | ${asStr(span.kind)} ${[route, target === route ? '' : target].filter(Boolean).join(' ')} | ${asNum(span.longestFrameMs).toFixed(1)} ms, ${asNum(span.droppedFrames)} dropped${turn}${image}`,
    )
  }
}

function printHelp(command: string): void {
  console.log(`
${command}: profile a running One iOS simulator or device app

usage:
  ${command} [--bundle-id <id>] [--udid <sim-udid>] [--duration <sec>] [-o <prefix>]
  ${command} --device <device-udid> --bundle-id <id> --scheme <url-scheme> [--duration <sec>] [-o <prefix>]
  ${command} --overlay <on|off|toggle> [--bundle-id <id>] [--udid <sim-udid>]
  ${command} --start|--stop [--bundle-id <id>] [--udid <sim-udid>] [-o <prefix>]
  ${command} --telemetry <jsonl> --source-maps <path> [-o <file>]
  ${command} --telemetry <jsonl> [--kind <kinds>] [--route <text>] [--target <text>] [--json]

options:
  --bundle-id <id>         App bundle identifier (auto-detected if one user app is running on simulator)
  --udid <id>              Simulator UDID (default: booted)
  --device <id>            Physical iOS device UDID (uses xcrun devicectl)
  --scheme <name>          App URL scheme for physical device trigger
  --duration <sec>         Capture window in seconds (default: 5)
  -o, --output <path>      Output file prefix or directory (default: /tmp/one-profile-<ts>)
  --source-maps <path>     Path to OneJavaScriptSourceMaps-<uuid>.json or build directory for AoT symbolication
  --telemetry <jsonl>      With --source-maps, symbolicate saved rolling snapshots and print JSON; alone, group their interaction spans
  --kind <kinds>           Show interaction spans of these kinds (comma separated: scroll,navigate,tap,type,sheet,idle)
  --route <text>           Show interaction spans whose route contains text
  --target <text>          Show interaction spans whose target contains text
  --interactions <mode>    Which interactions record spans: auto (default), explicit or off
  --overlay <mode>         Toggle floating overlay: on, off, or toggle
  --start                  Start profiling without waiting
  --stop                   Stop an active profile and pull artifacts
  --json                   Print JSON summary to stdout
`)
}

export function isRecord(value: unknown): value is Record<string, unknown> {
  return Boolean(value) && typeof value === 'object' && !Array.isArray(value)
}

export function asNum(value: unknown): number {
  return typeof value === 'number' && Number.isFinite(value) ? value : 0
}

export function asStr(value: unknown): string {
  return typeof value === 'string' ? value : ''
}

export function records(value: unknown): Record<string, unknown>[] {
  return Array.isArray(value) ? value.filter(isRecord) : []
}

export function parseNativeReport(value: unknown): NativeProfileReport | undefined {
  if (!isRecord(value)) return undefined
  const phasesRaw = isRecord(value.phases) ? value.phases : {}
  const phases: Record<string, number> = {}
  for (const [k, v] of Object.entries(phasesRaw)) {
    if (typeof v === 'number' && Number.isFinite(v)) phases[k] = v
  }
  const files = isRecord(value.files) ? value.files : {}
  const parseJsTiers = (raw: unknown): NativeProfileJsTiers | undefined => {
    if (!isRecord(raw)) return undefined
    return {
      aot: asNum(raw.aot),
      interpreter: asNum(raw.interpreter),
      interpreterBuiltin: asNum(raw.interpreterBuiltin),
      jit: asNum(raw.jit),
      host: asNum(raw.host),
      native: asNum(raw.native),
      regexp: asNum(raw.regexp),
      wasm: asNum(raw.wasm),
      unknown: asNum(raw.unknown),
    }
  }
  const parseFnList = (raw: unknown): NativeProfileFunction[] =>
    Array.isArray(raw)
      ? raw.filter(isRecord).map((row) => ({
          name: asStr(row.name),
          url: asStr(row.url),
          line: asNum(row.line),
          column: asNum(row.column),
          ...(typeof row.tier === 'string' && row.tier ? { tier: row.tier } : {}),
          ...(row.builtin === true ? { builtin: true } : {}),
          selfMs: asNum(row.selfMs),
          totalMs: asNum(row.totalMs),
          selfSamples: asNum(row.selfSamples),
          totalSamples: asNum(row.totalSamples),
          selfPct: asNum(row.selfPct),
        }))
      : []
  const jsTiers = parseJsTiers(value.jsTiers)
  const topJsFunctions = parseFnList(value.topJsFunctions)
  const topJsCallers = parseFnList(value.topJsCallers)
  const topInterpretedJsFunctions = parseFnList(value.topInterpretedJsFunctions)
  const topReactComponents = Array.isArray(value.topReactComponents)
    ? value.topReactComponents.filter(isRecord).map((row) => ({
        name: asStr(row.name),
        commits: asNum(row.commits),
        renders: asNum(row.renders),
        totalMs: asNum(row.totalMs),
        maxMs: asNum(row.maxMs),
      }))
    : []
  return {
    schema: asNum(value.schema),
    bundleId: asStr(value.bundleId),
    build: asStr(value.build),
    executableUUID: asStr(value.executableUUID),
    route: asStr(value.route),
    startWallMs: asNum(value.startWallMs),
    durationMs: asNum(value.durationMs),
    frames: asNum(value.frames),
    droppedFrames: asNum(value.droppedFrames),
    fps: asNum(value.fps),
    longestFrameMs: asNum(value.longestFrameMs),
    mainThreadBusyMs: asNum(value.mainThreadBusyMs),
    mainThreadBusyPct: asNum(value.mainThreadBusyPct),
    jsMs: asNum(value.jsMs),
    nativeMs: asNum(value.nativeMs),
    phases,
    jsSamples: asNum(value.jsSamples),
    ...(jsTiers ? { jsTiers } : {}),
    topJsFunctions,
    topJsCallers,
    ...(topInterpretedJsFunctions.length ? { topInterpretedJsFunctions } : {}),
    commitJournal: isRecord(value.commitJournal) ? value.commitJournal : undefined,
    reactCommits: asNum(value.reactCommits),
    topReactComponents,
    nativeSamples: asNum(value.nativeSamples),
    topNativeSelf: records(value.topNativeSelf),
    topNativeInclusive: records(value.topNativeInclusive),
    topNativeStacks: records(value.topNativeStacks),
    turnsOver16ms: asNum(value.turnsOver16ms),
    worstStall: isRecord(value.worstStall) ? value.worstStall : null,
    slowBridgeCalls: records(value.slowBridgeCalls),
    slowBridgeTotal: asNum(value.slowBridgeTotal),
    budget: isRecord(value.budget) ? value.budget : null,
    spans: records(value.spans),
    workWindows: records(value.workWindows),
    files: {
      cpuprofile: asStr(files.cpuprofile),
      trace: asStr(files.trace),
      summary: asStr(files.summary),
    },
  }
}

export function parseReportEnvelope(raw: string): {
  ok: boolean
  error?: string
  report?: NativeProfileReport
} {
  const parsed: unknown = JSON.parse(raw)
  if (!isRecord(parsed)) {
    return { ok: false, error: 'Invalid profiler response JSON' }
  }
  return {
    ok: Boolean(parsed.ok),
    error: typeof parsed.error === 'string' ? parsed.error : undefined,
    report: parseNativeReport(parsed.report),
  }
}

export async function runPerfNative(
  args: string[],
  command = 'one profile',
): Promise<number> {
  if (args.includes('--help') || args.includes('-h')) {
    printHelp(command)
    return 0
  }
  return profileNative(parseOneOptions('profile', args).values)
}

export async function profileNative(values: OneCliValues): Promise<number> {
  const filter: SpanFilter = {
    kinds: values.kind ? values.kind.split(',').filter(Boolean) : [],
    route: values.route,
    target: values.target,
  }
  if (values.interactions && !['auto', 'explicit', 'off'].includes(values.interactions))
    throw new Error('--interactions must be auto, explicit or off')

  if (values.telemetry && !values['source-maps']) {
    const snapshots = [...telemetryEvents(values.telemetry)].map((row) =>
      isRecord(row.details) ? row.details : row,
    )
    const spans = snapshots.flatMap((snapshot) =>
      records(snapshot.spans).map((span) => ({
        span,
        executableUUID: asStr(snapshot.executableUUID),
      })),
    )
    const groups = groupSpans(
      spans.map(({ span }) => span),
      filter,
    )
    const work = summarizeWork(snapshots, filter)
    const journalWork = summarizeJournalWork(snapshots, filter)
    if (values.json) console.log(JSON.stringify(groups, null, 2))
    else {
      printSpanGroups(groups)
      const measured = formatWork(work)
      if (measured.length) console.log(`\n${measured.join('\n')}`)
      const journal = formatJournalWork(journalWork)
      if (journal.length) console.log(`\n${journal.join('\n')}`)
      printLargestInteractionGaps(spans, filter)
    }
    return 0
  }
  if (values.telemetry && values['source-maps']) {
    const named = symbolicateTelemetry(values.telemetry, values['source-maps'], filter)
    if (values.output) writeFileSync(values.output, named, { mode: 0o600 })
    else process.stdout.write(named)
    return 0
  }

  const durationSec = Number(values.duration ?? 5)
  if (!Number.isFinite(durationSec) || durationSec <= 0) {
    throw new Error('--duration must be a positive number of seconds')
  }
  const commandId = randomUUID().slice(0, 12)
  const outPrefix = resolve(values.output ?? `/tmp/one-profile-${Date.now()}`)
  const outBase =
    existsSync(outPrefix) && statSync(outPrefix).isDirectory()
      ? join(outPrefix, `one-profile-${Date.now()}`)
      : outPrefix.replace(/\.(cpuprofile|trace\.json|summary\.json|json)$/, '')

  if (values.device) {
    const bundleId = values['bundle-id']
    if (!bundleId) throw new Error('--device requires --bundle-id')
    if (values.overlay) {
      if (!values.scheme)
        throw new Error('--device requires --scheme for runtime triggers')
      const mode =
        values.overlay === 'on' ? '1' : values.overlay === 'off' ? '0' : 'toggle'
      execFileSync(
        'xcrun',
        [
          'devicectl',
          'device',
          'process',
          'launch',
          '--device',
          values.device,
          '--payload-url',
          `${values.scheme}://__one_profiler/overlay?visible=${mode}`,
          '--',
          bundleId,
        ],
        { windowsHide: true },
      )
      console.log(`overlay ${values.overlay} sent to ${bundleId} on ${values.device}`)
      return 0
    }
    if (!values.scheme)
      throw new Error('--device requires --scheme to trigger capture on a running app')
    const url = values.stop
      ? `${values.scheme}://__one_profiler/stop?id=${commandId}`
      : `${values.scheme}://__one_profiler/start?id=${commandId}${values.start ? '' : '&duration=' + durationSec}`
    execFileSync(
      'xcrun',
      [
        'devicectl',
        'device',
        'process',
        'launch',
        '--device',
        values.device,
        '--payload-url',
        url,
        '--',
        bundleId,
      ],
      { windowsHide: true },
    )
    if (values.start) {
      console.log(`started profiling ${bundleId} on ${values.device}`)
      return 0
    }
    if (!values.stop) {
      await new Promise((r) => setTimeout(r, Math.round(durationSec * 1000) + 1500))
    }
    const device = values.device
    mkdirSync(dirname(outBase), { recursive: true })
    const pullDir = mkdtempSync(outBase + '-device-')
    const pull = (name: string) => {
      const local = join(pullDir, name)
      execFileSync(
        'xcrun',
        [
          'devicectl',
          'device',
          'copy',
          'from',
          '--device',
          device,
          '--domain-type',
          'appDataContainer',
          '--domain-identifier',
          bundleId,
          '--source',
          'Library/Application Support/OneProfiler/' + name,
          '--destination',
          local,
        ],
        { stdio: ['ignore', 'pipe', 'pipe'], timeout: 30_000, windowsHide: true },
      )
      return local
    }
    const outFiles = {
      cpuprofile: `${outBase}.cpuprofile`,
      trace: `${outBase}.trace.json`,
      summary: `${outBase}.summary.json`,
    }
    try {
      const env = parseReportEnvelope(
        readFileSync(pull(`result-${commandId}.json`), 'utf8'),
      )
      if (!env.ok || !env.report) throw new Error(env.error ?? 'Device profiler failed')
      const report = env.report
      const maps = loadSourceMapsBundle(values['source-maps'], report.executableUUID)
      const cpu = pull(basename(report.files.cpuprofile))
      const trace = pull(basename(report.files.trace))
      symbolicateCpuProfile(cpu, maps)
      symbolicateTrace(trace, maps)
      const traceAnalysis = analyzeReactTrace(trace)
      if (traceAnalysis.reparentedSubtrees.length)
        report.reparentedSubtrees = traceAnalysis.reparentedSubtrees
      if (traceAnalysis.heaviestReactCommits.length)
        report.heaviestReactCommits = traceAnalysis.heaviestReactCommits
      if (traceAnalysis.reactBreakdown)
        report.reactBreakdown = traceAnalysis.reactBreakdown
      symbolicateReport(report, maps)
      report.files = outFiles
      renameSync(cpu, outFiles.cpuprofile)
      renameSync(trace, outFiles.trace)
      writeFileSync(outFiles.summary, JSON.stringify(report, null, 2) + '\n')
      if (values.json) console.log(JSON.stringify(report, null, 2))
      else printSummary(report, outFiles, filter)
    } finally {
      rmSync(pullDir, { recursive: true, force: true })
    }
    return 0
  }

  const udid = values.udid
  const bundleId = values['bundle-id'] ?? detectSimulatorBundleId(udid)
  const action = values.overlay
    ? 'overlay'
    : values.start
      ? 'start'
      : values.stop
        ? 'stop'
        : 'capture'
  const payload: { id: string; action: string } & Record<string, unknown> = {
    id: commandId,
    action,
  }
  if (action === 'overlay') {
    if (values.overlay === 'on' || values.overlay === '1' || values.overlay === 'true') {
      payload.visible = true
    } else if (
      values.overlay === 'off' ||
      values.overlay === '0' ||
      values.overlay === 'false'
    ) {
      payload.visible = false
    }
  } else if (action === 'capture') {
    payload.durationMs = Math.round(durationSec * 1000)
    payload.sampleJs = true
    payload.react = true
  } else if (action === 'start') {
    payload.sampleJs = true
    payload.react = true
  }
  if (values.interactions && (action === 'capture' || action === 'start'))
    payload.interactions = values.interactions

  const timeoutMs =
    action === 'capture' ? Math.round(durationSec * 1000) + 15_000 : 10_000
  const rawResult = await requestSimulatorProfile(udid, bundleId, payload, timeoutMs)

  if (action === 'overlay' || action === 'start') {
    if (values.json) console.log(rawResult)
    else console.log(`${action} succeeded for ${bundleId}`)
    return 0
  }

  const env = parseReportEnvelope(rawResult)
  if (!env.ok || !env.report) {
    throw new Error(env.error ?? 'Profiler capture failed')
  }

  const report = env.report
  const maps = loadSourceMapsBundle(values['source-maps'], report.executableUUID)
  const outFiles = {
    cpuprofile: `${outBase}.cpuprofile`,
    trace: `${outBase}.trace.json`,
    summary: `${outBase}.summary.json`,
  }
  mkdirSync(dirname(outBase), { recursive: true })
  if (report.files.cpuprofile && existsSync(report.files.cpuprofile)) {
    copyFileSync(report.files.cpuprofile, outFiles.cpuprofile)
    symbolicateCpuProfile(outFiles.cpuprofile, maps)
  }
  if (report.files.trace && existsSync(report.files.trace)) {
    copyFileSync(report.files.trace, outFiles.trace)
    symbolicateTrace(outFiles.trace, maps)
    const traceAnalysis = analyzeReactTrace(outFiles.trace)
    if (traceAnalysis.reparentedSubtrees.length)
      report.reparentedSubtrees = traceAnalysis.reparentedSubtrees
    if (traceAnalysis.heaviestReactCommits.length)
      report.heaviestReactCommits = traceAnalysis.heaviestReactCommits
    if (traceAnalysis.reactBreakdown) report.reactBreakdown = traceAnalysis.reactBreakdown
  }
  symbolicateReport(report, maps)
  report.files = outFiles
  writeFileSync(outFiles.summary, JSON.stringify(report, null, 2) + '\n')

  if (values.json) console.log(JSON.stringify(report, null, 2))
  else printSummary(report, outFiles, filter)
  return 0
}
