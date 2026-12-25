import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { parseUnifiedDiff } from '../../../one-v3/src/code/diff'
import type { DiffHunk, DiffLine } from '../../../one-v3/src/code/types'

export type PatchedFile = {
  readonly path: string
  readonly hunks: readonly DiffHunk[]
}

// each file a `diff -u` patch changes, named without its first path component, as `patch -p1`
export function patchedFiles(patch: string): PatchedFile[] {
  return patch
    .replace(/\r\n?/g, '\n')
    .split(/^(?=--- .*\n\+\+\+ )/m)
    .filter((section) => section.startsWith('--- '))
    .map((section) => {
      const path = /^\+\+\+ [^/\s]+\/(\S+)/m.exec(section)?.[1]
      if (!path)
        throw new Error(`A patch section names no file:\n${section.slice(0, 200)}`)
      return { path, hunks: parseUnifiedDiff(section, { intraline: false }) }
    })
}

type LineEnd = '\n' | '\r\n' | ''
type Line = { readonly content: string; readonly end: LineEnd }

// a text's lines, each with the end that follows it, empty for a last line the text ends without one
const textLines = (text: string): Line[] =>
  (text.match(/[^\n]*\n|[^\n]+$/g) ?? []).map((line) => {
    const end: LineEnd = line.endsWith('\r\n') ? '\r\n' : line.endsWith('\n') ? '\n' : ''
    return { content: line.slice(0, line.length - end.length), end }
  })

// a line as `patch` compares it: a CRLF end matches an LF one, a missing end matches only a missing end
const comparable = ({ content, end }: Line) => (end === '' ? content : content + '\n')

const blockAt = (lines: readonly string[], block: readonly string[], at: number) =>
  at >= 0 &&
  at + block.length <= lines.length &&
  block.every((line, index) => lines[at + index] === line)

type HunkPlacement = {
  readonly guess: number
  readonly frozen: number
  readonly atFileStart: boolean
  readonly leading: number
  readonly trailing: number
}

// where `patch --fuzz=0` puts a hunk's old lines, as GNU patch's locate_hunk does: at the header's line moved by
// the offset the hunk before it moved by, else at the nearest line they match, a later line first, never inside a
// change already made; with less context before than after, a hunk the header puts at line 1 matches only there,
// and with less context after than before, a hunk matches only at the file's end
function locateHunk(
  compared: readonly string[],
  block: readonly string[],
  placement: HunkPlacement,
) {
  const { guess, frozen, atFileStart, leading, trailing } = placement
  if (block.length === 0) return guess
  const matches = (at: number) => blockAt(compared, block, at)
  const context = Math.max(leading, trailing)
  const maxForward = compared.length - block.length + (trailing - context) - guess
  const maxBackward = Math.min(guess - (frozen - context), guess)
  if (leading < context && atFileStart)
    return frozen <= leading && maxForward + guess >= 0 && matches(0) ? 0 : undefined
  if (trailing < context) {
    const end = compared.length - block.length
    return guess - end <= maxBackward && matches(end) ? end : undefined
  }
  for (let offset = 0; offset <= Math.max(maxForward, maxBackward); offset++) {
    if (offset <= maxForward && matches(guess + offset)) return guess + offset
    if (offset > 0 && offset <= maxBackward && matches(guess - offset))
      return guess - offset
  }
  return undefined
}

// each hunk where `patch --fuzz=0` puts it, the source's lines between hunks and its context lines kept as they are
export function applyHunks(source: string, hunks: readonly DiffHunk[], label: string) {
  const eol = source.includes('\r\n') ? '\r\n' : '\n'
  const hunkLine = ({ content, noNewlineAtEnd }: DiffLine): Line => ({
    content,
    end: noNewlineAtEnd ? '' : eol,
  })
  const input = textLines(source)
  const compared = input.map(comparable)
  const output: Line[] = []
  let frozen = 0
  let offset = 0
  const copyTill = (line: number) => {
    if (line < frozen)
      throw new Error(`${label}: a hunk changes lines the hunk before it changed`)
    output.push(...input.slice(frozen, line))
    frozen = line
  }
  for (const hunk of hunks) {
    const block = hunk.lines
      .filter(({ type }) => type !== 'add')
      .map((line) => comparable(hunkLine(line)))
    const afterCount = hunk.lines.filter(({ type }) => type !== 'delete').length
    if (block.length !== hunk.oldCount || afterCount !== hunk.newCount)
      throw new Error(
        `${label}: the hunk ${hunk.header} does not hold the lines it counts`,
      )
    const changes = hunk.lines.map(({ type }) => type !== 'context')
    const leading = changes.indexOf(true)
    if (leading < 0) throw new Error(`${label}: the hunk ${hunk.header} changes nothing`)
    const trailing = changes.length - 1 - changes.lastIndexOf(true)
    const nominal = hunk.oldCount === 0 ? hunk.oldStart : hunk.oldStart - 1
    const at = locateHunk(compared, block, {
      guess: nominal + offset,
      frozen,
      atFileStart: nominal <= 0,
      leading,
      trailing,
    })
    if (at === undefined)
      throw new Error(`${label}: the hunk ${hunk.header} does not apply`)
    offset = at - nominal
    let old = at
    for (const line of hunk.lines) {
      switch (line.type) {
        case 'context':
          old++
          break
        case 'delete':
          copyTill(old)
          frozen = ++old
          break
        case 'add':
          copyTill(old)
          output.push(hunkLine(line))
          break
        default: {
          const unknown: never = line.type
          throw new Error(`${label}: a hunk line of type ${String(unknown)}`)
        }
      }
    }
  }
  copyTill(input.length)
  return output.map(({ content, end }) => content + end).join('')
}

// the text of one file a patch changes, with the patch applied to `source`
export function patchedSource(patchFile: string, path: string, source: string) {
  const file = patchedFiles(readFileSync(patchFile, 'utf8')).find(
    (patched) => patched.path === path,
  )
  if (!file) throw new Error(`${patchFile} changes no ${path}`)
  return applyHunks(source, file.hunks, `${patchFile}: ${path}`)
}

// `patch -p1` run in `directory`
export function applyPatchFile(patchFile: string, directory: string) {
  for (const { path, hunks } of patchedFiles(readFileSync(patchFile, 'utf8'))) {
    const file = join(directory, path)
    writeFileSync(
      file,
      applyHunks(readFileSync(file, 'utf8'), hunks, `${patchFile}: ${path}`),
    )
  }
}
