import { SourceMap as BunSourceMap } from 'node:module'
import { posix } from 'node:path'
import { SourceMapWriter, vlqDigits } from './sourceMapEncoding'

export type FlatSourceMap = {
  version: 3
  file?: string
  sourceRoot?: string
  sources: (string | null)[]
  sourcesContent?: (string | null)[]
  names: string[]
  mappings: string
  ignoreList?: number[]
  debugId?: string
}

type Location = {
  source: string
  line: number
  column: number
  name?: string
  content: string | null
  ignored: boolean
}

type Row = {
  segments: number[]
  nativeColumns?: number[]
}

type Leaf = {
  line: number
  column: number
  endLine: number
  endColumn: number
  rows: Row[]
  sourceMap: BunSourceMap
  sources: (string | null)[]
  contents: (string | null)[] | undefined
  ignored: Set<number>
}

function object(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

function stringsOrNull(value: unknown): value is (string | null)[] {
  return (
    Array.isArray(value) &&
    value.every((item) => typeof item === 'string' || item === null)
  )
}

export function parseFlatSourceMap(value: unknown): FlatSourceMap {
  if (
    !object(value) ||
    value.version !== 3 ||
    !stringsOrNull(value.sources) ||
    typeof value.mappings !== 'string'
  )
    throw new Error('Invalid source map')

  const ignoreList = value.ignoreList ?? value.x_google_ignoreList
  return {
    version: 3,
    file: typeof value.file === 'string' ? value.file : undefined,
    sourceRoot: typeof value.sourceRoot === 'string' ? value.sourceRoot : undefined,
    sources: value.sources,
    sourcesContent: stringsOrNull(value.sourcesContent)
      ? value.sourcesContent
      : undefined,
    names:
      Array.isArray(value.names) &&
      value.names.every((name): name is string => typeof name === 'string')
        ? value.names
        : [],
    mappings: value.mappings,
    ignoreList: Array.isArray(ignoreList)
      ? ignoreList.filter(
          (index): index is number => Number.isInteger(index) && index >= 0,
        )
      : undefined,
    debugId: typeof value.debugId === 'string' ? value.debugId : undefined,
  }
}

const urlScheme = /^[a-zA-Z][a-zA-Z\d+.-]*:/

function resolveSource(source: string, root: string, file: string) {
  if (urlScheme.test(source)) return source
  if (urlScheme.test(root)) return new URL(source, root.replace(/\/?$/, '/')).href
  const path = root && !source.startsWith('/') ? posix.join(root, source) : source
  if (file && URL.canParse(path, file)) return new URL(path, file).href
  if (path.startsWith('/') || !file) return path
  const directory = file.slice(0, file.lastIndexOf('/') + 1)
  return directory ? posix.join(directory, path) : path
}

// bun owns the source, line, column and name deltas. keep only each generated
// column and its field count so lookup can distinguish gaps and unnamed segments.
function mappingRows(mappings: string) {
  const lines = mappings.split(';')
  let changed = false
  const rows = lines.map((line, row): Row => {
    const segments: number[] = []
    let column = 0
    let irregular = false
    let cursor = 0
    while (cursor < line.length) {
      let delta = 0
      let scale = 1
      for (;;) {
        const digit = vlqDigits[line.charCodeAt(cursor++)]
        if (digit === undefined || digit < 0) throw new Error('Invalid source map digit')
        delta += (digit & 31) * scale
        if (digit < 32) break
        scale *= 32
      }
      const offset = Math.floor(delta / 2) * (delta % 2 ? -1 : 1)
      irregular ||= segments.length > 0 && offset <= 0
      column += offset
      let fields = 1
      for (; cursor < line.length && line.charCodeAt(cursor) !== 44; cursor++) {
        if (vlqDigits[line.charCodeAt(cursor)] < 32) fields++
      }
      segments.push(column * 8 + fields)
      cursor++
    }
    if (!irregular) return { segments }
    // give duplicate columns distinct positions in bun while retaining their trace order.
    changed = true
    lines[row] = line.replace(/(^|,)[g-z0-9+/]*[A-Za-f]/g, (_, separator: string) =>
      separator ? ',C' : 'A',
    )
    const order = segments.map((_, index) => index)
    order.sort((a, b) => segmentColumn(segments[a]) - segmentColumn(segments[b]))
    return { segments: order.map((index) => segments[index]), nativeColumns: order }
  })
  return { rows, mappings: changed ? lines.join(';') : mappings }
}

function segmentColumn(segment: number) {
  return Math.floor(segment / 8)
}

function before(line: number, column: number, otherLine: number, otherColumn: number) {
  return line < otherLine || (line === otherLine && column < otherColumn)
}

function leavesFor(
  value: unknown,
  file: string,
  leaves: Leaf[],
  line = 0,
  column = 0,
  endLine = Infinity,
  endColumn = Infinity,
) {
  if (object(value) && value.version === 3 && Array.isArray(value.sections)) {
    const sections = value.sections.map((section: unknown) => {
      if (
        !object(section) ||
        !object(section.offset) ||
        typeof section.offset.line !== 'number' ||
        typeof section.offset.column !== 'number' ||
        !Number.isSafeInteger(section.offset.line) ||
        !Number.isSafeInteger(section.offset.column) ||
        section.offset.line < 0 ||
        section.offset.column < 0
      )
        throw new Error('Invalid indexed source map section')
      return {
        line: line + section.offset.line,
        column: (section.offset.line === 0 ? column : 0) + section.offset.column,
        map: section.map,
      }
    })
    for (const [index, section] of sections.entries()) {
      const next = sections[index + 1]
      if (next && !before(section.line, section.column, next.line, next.column))
        throw new Error('Unordered indexed source map sections')
      if (!before(section.line, section.column, endLine, endColumn)) break
      const earlier = next && before(next.line, next.column, endLine, endColumn)
      leavesFor(
        section.map,
        file,
        leaves,
        section.line,
        section.column,
        earlier ? next.line : endLine,
        earlier ? next.column : endColumn,
      )
    }
    return
  }

  const map = parseFlatSourceMap(value)
  const decoded = mappingRows(map.mappings)
  leaves.push({
    line,
    column,
    endLine,
    endColumn,
    rows: decoded.rows,
    sourceMap: new BunSourceMap({
      version: 3,
      file: map.file ?? '',
      sourceRoot: '',
      // keep source indices even when two source URLs are identical.
      sources: map.sources.map((_, index) => String(index)),
      sourcesContent: [],
      names: map.names,
      mappings: decoded.mappings,
    }),
    sources: map.sources.map((source) =>
      source === null ? null : resolveSource(source, map.sourceRoot ?? '', file),
    ),
    contents: map.sourcesContent,
    ignored: new Set(map.ignoreList),
  })
}

function original(
  leaf: Leaf,
  line: number,
  row: Row,
  segmentIndex: number,
): Location | undefined {
  const segment = row.segments[segmentIndex]
  if (segment === undefined || segment % 8 === 1) return
  const column = row.nativeColumns?.[segmentIndex] ?? segmentColumn(segment)
  const entry = leaf.sourceMap.findEntry(line, column)
  if (!('originalSource' in entry)) return
  const index = leaf.sources.length === 1 ? 0 : Number(entry.originalSource)
  const source = leaf.sources[index]
  if (source == null) return
  return {
    source,
    line: entry.originalLine,
    column: entry.originalColumn,
    // bun carries the previous name through 4-field segments.
    name:
      segment % 8 === 5 && 'name' in entry && typeof entry.name === 'string'
        ? entry.name
        : undefined,
    content: leaf.contents?.[index] ?? null,
    ignored: leaf.ignored.has(index),
  }
}

function mapInput(input: unknown): unknown {
  return typeof input === 'string' ? JSON.parse(input) : input
}

export class SourceMapTrace {
  private readonly leaves: Leaf[] = []

  constructor(input: unknown, file = '') {
    leavesFor(mapInput(input), file, this.leaves)
  }

  get firstSource() {
    return this.leaves[0]?.sources[0] ?? undefined
  }

  position(line: number, column: number) {
    let low = 0
    let high = this.leaves.length
    while (low < high) {
      const middle = (low + high) >>> 1
      const { line: startLine, column: startColumn } = this.leaves[middle]
      if (before(line, column, startLine, startColumn)) high = middle
      else low = middle + 1
    }
    const leaf = this.leaves[low - 1]
    if (!leaf || !before(line, column, leaf.endLine, leaf.endColumn)) return
    const row = leaf.rows[line - leaf.line]
    if (!row) return
    const localColumn = line === leaf.line ? column - leaf.column : column
    low = 0
    high = row.segments.length
    while (low < high) {
      const middle = (low + high) >>> 1
      if (segmentColumn(row.segments[middle]) < localColumn) low = middle + 1
      else high = middle
    }
    const index = segmentColumn(row.segments[low]) === localColumn ? low : low - 1
    return original(leaf, line - leaf.line, row, index)
  }

  firstPosition(line: number, preferName = false) {
    let first: Location | undefined
    for (const leaf of this.leaves) {
      if (leaf.line > line) break
      const localLine = line - leaf.line
      const row = leaf.rows[localLine]
      if (!row) continue
      for (let index = 0; index < row.segments.length; index++) {
        const column =
          segmentColumn(row.segments[index]) + (localLine === 0 ? leaf.column : 0)
        if (!before(line, column, leaf.endLine, leaf.endColumn)) break
        const position = original(leaf, localLine, row, index)
        if (!position) continue
        if (!preferName || position.name) return position
        first ??= position
      }
    }
    return first
  }

  forEach(visit: (line: number, column: number, position: Location | undefined) => void) {
    for (const [index, leaf] of this.leaves.entries()) {
      for (const [localLine, row] of leaf.rows.entries()) {
        const line = leaf.line + localLine
        if (line > leaf.endLine) break
        // a new section owns the range before its first mapped segment as well.
        if (localLine === 0 && segmentColumn(row.segments[0]) !== 0)
          visit(line, leaf.column, undefined)
        for (let index = 0; index < row.segments.length; index++) {
          const column =
            segmentColumn(row.segments[index]) + (localLine === 0 ? leaf.column : 0)
          if (!before(line, column, leaf.endLine, leaf.endColumn)) break
          visit(line, column, original(leaf, localLine, row, index))
        }
      }
      const next = this.leaves[index + 1]
      if (
        Number.isFinite(leaf.endLine) &&
        (!next || before(leaf.endLine, leaf.endColumn, next.line, next.column))
      ) {
        visit(leaf.endLine, leaf.endColumn, undefined)
      }
    }
  }
}

export function remapSourceMap(
  input: unknown,
  load: (source: string) => { map: string | FlatSourceMap; file?: string } | undefined,
  file = '',
): FlatSourceMap {
  const map = mapInput(input)
  const trace = new SourceMapTrace(map, file)
  const inputs = new Map<string, SourceMapTrace | undefined>()
  const sources = new Map<string, number>()
  const names = new Map<string, number>()
  const sourcesContent: (string | null)[] = []
  const ignoreList = new Set<number>()
  const writer = new SourceMapWriter()
  let line = 0
  let last: Location | undefined
  let lastName: string | undefined
  trace.forEach((row, col, position) => {
    const outer = position
    if (outer) {
      if (!inputs.has(outer.source)) {
        const inner = load(outer.source)
        inputs.set(
          outer.source,
          inner && new SourceMapTrace(inner.map, inner.file ?? outer.source),
        )
      }
      const inner = inputs.get(outer.source)
      if (inner) position = inner.position(outer.line, outer.column)
    }
    if (row !== line) {
      line = row
      last = undefined
      lastName = undefined
    }
    const name = position && (position.name ?? outer?.name)
    if (
      position?.source === last?.source &&
      position?.line === last?.line &&
      position?.column === last?.column &&
      name === lastName
    )
      return

    last = position
    lastName = name
    if (!position) {
      writer.add(row, col)
      return
    }
    let index = sources.get(position.source)
    if (index === undefined) {
      index = sources.size
      sources.set(position.source, index)
      sourcesContent.push(position.content)
    } else if (position.content != null) {
      sourcesContent[index] = position.content
    }
    if (position.ignored) ignoreList.add(index)
    let nameIndex = name === undefined ? undefined : names.get(name)
    if (name !== undefined && nameIndex === undefined) {
      nameIndex = names.size
      names.set(name, nameIndex)
    }
    writer.add(row, col, index, position.line, position.column, nameIndex)
  })
  return {
    version: 3,
    file: object(map) && typeof map.file === 'string' ? map.file : undefined,
    names: [...names.keys()],
    sources: [...sources.keys()],
    sourcesContent,
    mappings: writer.finish(),
    ignoreList: [...ignoreList].sort((a, b) => a - b),
    debugId: object(map) && typeof map.debugId === 'string' ? map.debugId : undefined,
  }
}

export function composeSourceMaps(map: string, previous: string | undefined): string {
  return previous
    ? JSON.stringify(remapSourceMap(map, () => ({ map: previous, file: '' })))
    : map
}

export function readInlineSourceMap(contents: string) {
  const match =
    /(?:^|\r?\n)[ \t]*\/\/[#@] sourceMappingURL=data:application\/json(?:;charset=[^;,]+)?(;base64)?,([^\s]+)\s*$/.exec(
      contents,
    )
  if (match)
    return {
      contents: contents.slice(0, match.index),
      map: match[1]
        ? Buffer.from(match[2], 'base64').toString()
        : decodeURIComponent(match[2]),
    }
}
