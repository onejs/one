import { createHash } from 'node:crypto'
import path from 'node:path'
import { maskSwiftCode } from './swift-source-mask'

export const ONE_SDK_BINDING_SHARDS = 8
export const ONE_SDK_BINDING_SHARD_MIN_BYTES = 256 * 1024

interface SourceLine {
  text: string
  line: number
}

type BindingChunk =
  | { kind: 'enumDecl'; enumName: string; lines: SourceLine[] }
  | { kind: 'top'; key: string; lines: SourceLine[] }
  | { kind: 'enumMember'; enumName: string; key: string; lines: SourceLine[] }

export interface ShardedBindingFile {
  name: string
  source: string
  originalName: string
  // 1-based original source line for each 0-based line in `source` (0 for synthetic lines)
  lineMap: number[]
}

function unsharded(name: string, source: string): ShardedBindingFile[] {
  const lineCount = source.split('\n').length
  return [
    {
      name,
      source,
      originalName: name,
      lineMap: Array.from({ length: lineCount }, (_, index) => index + 1),
    },
  ]
}

function chunkKey(lines: readonly SourceLine[]): string {
  for (const { text } of lines) {
    const trimmed = text.trim()
    if (trimmed !== '' && !trimmed.startsWith('//')) return trimmed
  }
  return lines.map((item) => item.text).join('\n')
}

function stableShardIndex(key: string, shardCount: number): number {
  return createHash('sha256').update(key).digest().readUInt32BE(0) % shardCount
}

// split large generated binding files across compilation units so swiftc can
// compile OneSDKBindings in parallel under -no-whole-module-optimization and
// incremental rebuilds recompile only changed shards.
export function shardOneSDKBindingSource(
  name: string,
  source: string,
  shardCount = ONE_SDK_BINDING_SHARDS,
): ShardedBindingFile[] {
  if (
    shardCount <= 1 ||
    !name.endsWith('.swift') ||
    name.endsWith('.types.swift') ||
    source.length < ONE_SDK_BINDING_SHARD_MIN_BYTES
  ) {
    return unsharded(name, source)
  }
  const masked = maskSwiftCode(source)
  if (/\bfileprivate\b/.test(masked)) return unsharded(name, source)
  const lines = source.split('\n')
  const maskedLines = masked.split('\n')
  if (lines.length !== maskedLines.length) return unsharded(name, source)

  const headerLines: SourceLine[] = []
  let index = 0
  function consumeImports(): boolean {
    let conditionalDepth = 0
    for (; index < lines.length; index++) {
      const text = lines[index]!
      const trimmed = text.trim()
      if (trimmed.startsWith('#if ')) conditionalDepth++
      else if (conditionalDepth > 0 && trimmed === '#endif') conditionalDepth--
      else if (
        trimmed !== '' &&
        !trimmed.startsWith('// generated ') &&
        !trimmed.startsWith('import ') &&
        !(conditionalDepth > 0 && (trimmed.startsWith('#elseif ') || trimmed === '#else'))
      )
        break
      headerLines.push({ text, line: index + 1 })
    }
    return conditionalDepth === 0
  }
  if (!consumeImports()) return unsharded(name, source)

  const chunks: BindingChunk[] = []
  let depth = 0
  let pending: SourceLine[] = []
  let hadBrace = false
  let inImplementation = false
  let inOpen = false
  let openDeclarations = 0
  let activeEnum: string | null = null
  let enumDeclLine = 0
  let memberLines: SourceLine[] = []
  let memberHadBrace = false

  for (; index < lines.length; index++) {
    const text = lines[index]!
    const lineNo = index + 1
    const maskedLine = maskedLines[index]!
    if (depth === 0 && /^\s*#if /.test(maskedLine)) {
      if (!consumeImports() || index !== lines.length) return unsharded(name, source)
      break
    }
    // only directives between chunks can separate a condition from its body.
    if ((depth === 0 || (depth === 1 && activeEnum !== null)) && /^\s*#/.test(maskedLine))
      return unsharded(name, source)
    let delta = 0
    for (let i = 0; i < maskedLine.length; i++) {
      const ch = maskedLine[i]
      if (ch === '{') delta++
      else if (ch === '}') delta--
    }
    if (activeEnum === null) {
      if (
        depth === 0 &&
        !hadBrace &&
        /^\s*(?:@\w+(?:\([^)]*\))?\s+)*private\b/.test(maskedLine)
      ) {
        return unsharded(name, source)
      }
      if (
        depth === 0 &&
        !hadBrace &&
        !inImplementation &&
        text.startsWith('// implementation ')
      ) {
        inImplementation = true
        pending.push({ text, line: lineNo })
        continue
      }
      if (inImplementation) {
        pending.push({ text, line: lineNo })
        depth += delta
        if (depth < 0) return unsharded(name, source)
        if (depth === 0 && text === '// end implementation') {
          chunks.push({ kind: 'top', key: chunkKey(pending), lines: pending })
          pending = []
          hadBrace = false
          inImplementation = false
        }
        continue
      }
      if (depth === 0 && !hadBrace && !inOpen && text.startsWith('// open ')) {
        inOpen = true
        openDeclarations = 0
        pending.push({ text, line: lineNo })
        continue
      }
      if (inOpen) {
        pending.push({ text, line: lineNo })
        if (delta !== 0 || depth > 0) hadBrace = true
        depth += delta
        if (depth < 0) return unsharded(name, source)
        if (hadBrace && depth === 0) {
          openDeclarations++
          hadBrace = false
          // each `// open` block emits a protocol followed by its conforming extension
          if (openDeclarations === 2) {
            chunks.push({ kind: 'top', key: chunkKey(pending), lines: pending })
            pending = []
            inOpen = false
            openDeclarations = 0
          }
        }
        continue
      }
      const enumMatch =
        depth === 0 &&
        !hadBrace &&
        pending.every(
          (item) => item.text.trim() === '' || item.text.trim().startsWith('//'),
        )
          ? /^enum (OneSDK_\w+)\s*\{\s*$/.exec(maskedLine)
          : null
      if (enumMatch && delta === 1) {
        const enumName = enumMatch[1]!
        const prefix = pending.filter((item) => item.text.trim() !== '')
        enumDeclLine = lineNo
        chunks.push({
          kind: 'enumDecl',
          enumName,
          lines: [...prefix, { text: `enum ${enumName} {}`, line: lineNo }],
        })
        pending = []
        activeEnum = enumName
        depth = 1
        continue
      }
      if (depth === 0 && !hadBrace && text.trim() === '' && pending.length === 0) {
        continue
      }
      pending.push({ text, line: lineNo })
      if (delta !== 0 || depth > 0) hadBrace = true
      depth += delta
      if (depth < 0) return unsharded(name, source)
      if (hadBrace && depth === 0) {
        chunks.push({ kind: 'top', key: chunkKey(pending), lines: pending })
        pending = []
        hadBrace = false
      }
    } else {
      const nextDepth = depth + delta
      if (nextDepth < 0) return unsharded(name, source)
      if (depth === 1 && nextDepth === 0) {
        if (memberHadBrace || maskedLine.trim() !== '}') return unsharded(name, source)
        if (
          memberLines.some(
            (item) => item.text.trim() !== '' && !item.text.trim().startsWith('//'),
          )
        ) {
          chunks.push({
            kind: 'enumMember',
            enumName: activeEnum,
            key: chunkKey(memberLines),
            lines: memberLines,
          })
        }
        activeEnum = null
        depth = 0
        memberLines = []
        continue
      }
      if (
        depth === 1 &&
        !memberHadBrace &&
        /^\s*(?:@\w+(?:\([^)]*\))?\s+)*private\b/.test(maskedLine)
      ) {
        return unsharded(name, source)
      }
      if (depth === 1 && !memberHadBrace && text.trim() === '') {
        depth = nextDepth
        continue
      }
      memberLines.push({ text, line: lineNo })
      if (nextDepth > 1 || delta !== 0) memberHadBrace = true
      depth = nextDepth
      if (
        (memberHadBrace && depth === 1) ||
        (!memberHadBrace &&
          depth === 1 &&
          /^\s*(?:@\w+(?:\([^)]*\))?\s+)*static\s+let\b/.test(maskedLine))
      ) {
        chunks.push({
          kind: 'enumMember',
          enumName: activeEnum,
          key: chunkKey(memberLines),
          lines: memberLines,
        })
        memberLines = []
        memberHadBrace = false
      }
    }
  }

  if (
    depth !== 0 ||
    activeEnum !== null ||
    inImplementation ||
    inOpen ||
    pending.some(
      (item) => item.text.trim() !== '' && !item.text.trim().startsWith('//'),
    ) ||
    chunks.length < shardCount
  ) {
    return unsharded(name, source)
  }

  const buckets: BindingChunk[][] = Array.from({ length: shardCount }, () => [])
  for (const chunk of chunks) {
    if (chunk.kind === 'enumDecl') {
      buckets[0]!.push(chunk)
    } else {
      buckets[stableShardIndex(chunk.key, shardCount)]!.push(chunk)
    }
  }
  const nonEmpty = buckets
    .map((bucket, index) => ({ bucket, index }))
    .filter(({ bucket }) => bucket.length > 0)
  if (nonEmpty.length < 2) return unsharded(name, source)

  while (headerLines.length > 0 && headerLines.at(-1)!.text.trim() === '') {
    headerLines.pop()
  }
  const stem = name.slice(0, -'.swift'.length)
  return nonEmpty.map(({ bucket, index: shardIndex }) => {
    const outLines: string[] = []
    const lineMap: number[] = []
    const pushLine = (text: string, origLine: number) => {
      outLines.push(text)
      lineMap.push(origLine)
    }
    for (const item of headerLines) pushLine(item.text, item.line)
    pushLine('', 0)

    let openEnum: string | null = null
    let enumBody: SourceLine[][] = []
    let hasPart = false
    const startPart = () => {
      if (hasPart) pushLine('', 0)
      hasPart = true
    }
    const flushEnum = () => {
      if (!openEnum) return
      startPart()
      pushLine(`extension ${openEnum} {`, enumDeclLine)
      for (let i = 0; i < enumBody.length; i++) {
        if (i > 0) pushLine('', 0)
        for (const item of enumBody[i]!) pushLine(item.text, item.line)
      }
      pushLine('}', enumDeclLine)
      openEnum = null
      enumBody = []
    }
    for (const chunk of bucket) {
      if (chunk.kind === 'enumMember') {
        if (openEnum !== chunk.enumName) {
          flushEnum()
          openEnum = chunk.enumName
        }
        enumBody.push(chunk.lines)
      } else {
        flushEnum()
        startPart()
        for (const item of chunk.lines) pushLine(item.text, item.line)
      }
    }
    flushEnum()
    pushLine('', 0)
    return {
      name: `${stem}_${shardIndex}.swift`,
      source: outLines.join('\n'),
      originalName: name,
      lineMap,
    }
  })
}

// maps sharded OneSDKBindings diagnostics (swiftc line errors and wasm-ld
// object filenames) back to the unsharded source filename and line numbers so
// sdk-generator's reemitForWasi matches entries against its unsharded output.
export function translateShardedOneSDKDiagnostic(
  diagnostic: string,
  shards: ReadonlyMap<string, ShardedBindingFile> | undefined,
): string {
  const originalObjects = diagnostic.replace(
    /\/objc-load-first-(?=OneSDK_\w+(?:\.types)?\.swift\.o:)/g,
    '/',
  )
  if (!shards?.size) return originalObjects
  return originalObjects
    .split('\n')
    .map((line) => {
      const source = /^(.*?)([^/:\s]+_\d+\.swift):(\d+):(\d+)(:.*)$/.exec(line)
      if (source) {
        const shard = shards.get(source[2]!)
        if (shard) {
          const lineNumber = Number(source[3])
          const originalLine = shard.lineMap[lineNumber - 1]
          if (!originalLine) return ''
          const originalBase = path.posix.basename(shard.originalName)
          return `${source[1]}${originalBase}:${originalLine}:${source[4]}${source[5]}`
        }
      }
      return line.replace(/([^/:\s]+_\d+\.swift)\.o\b/g, (full, file: string) => {
        const shard = shards.get(file)
        return shard ? `${path.posix.basename(shard.originalName)}.o` : full
      })
    })
    .join('\n')
}
