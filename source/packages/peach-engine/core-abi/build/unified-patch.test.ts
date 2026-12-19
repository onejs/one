import { afterEach, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { applyHunks, applyPatchFile, patchedFiles, patchedSource } from './unified-patch'

const patch = [
  '--- a/cpp/Greeting.cpp',
  '+++ b/cpp/Greeting.cpp',
  '@@ -2,3 +2,3 @@',
  ' int greet() {',
  '-  return hello();',
  '+  return hello(world);',
  '',
  '--- a/cpp/Other.hpp',
  '+++ b/cpp/Other.hpp',
  '@@ -1,1 +1,2 @@',
  ' #pragma once',
  '+#include <string>',
  '',
].join('\n')

const folders: string[] = []
afterEach(() => {
  for (const folder of folders.splice(0)) rmSync(folder, { recursive: true, force: true })
})

function scratch() {
  const folder = mkdtempSync(join(tmpdir(), 'one-patch-'))
  folders.push(folder)
  return folder
}

function patchFileOf(text: string, folder = scratch()) {
  const file = join(folder, 'change.patch')
  writeFileSync(file, text)
  return file
}

const greeting = ['// greeting', 'int greet() {', '  return hello();', '', '}'].join('\n')

const hunksOf = (...lines: readonly string[]) => {
  const [file] = patchedFiles(['--- a/f', '+++ b/f', ...lines, ''].join('\n'))
  if (!file) throw new Error('the patch changes no file')
  return file.hunks
}

test('a patch names each file it changes without its first path component', () => {
  expect(patchedFiles(patch).map(({ path }) => path)).toEqual([
    'cpp/Greeting.cpp',
    'cpp/Other.hpp',
  ])
})

test('a blank line inside a hunk is an empty context line, as patch reads it', () => {
  const [file] = patchedFiles(
    readFileSync(
      join(import.meta.dir, '../native/nitro-0.37.1-promise-receiver.patch'),
      'utf8',
    ),
  )
  if (!file) throw new Error('the Nitro patch changes no file')
  for (const hunk of file.hunks)
    expect(hunk.lines.filter(({ type }) => type !== 'add').length).toBe(hunk.oldCount)
})

test('a hunk applies where its header places it, keeping the source’s line endings', () => {
  expect(patchedSource(patchFileOf(patch), 'cpp/Greeting.cpp', greeting)).toBe(
    ['// greeting', 'int greet() {', '  return hello(world);', '', '}'].join('\n'),
  )
  expect(
    patchedSource(
      patchFileOf(patch),
      'cpp/Greeting.cpp',
      greeting.replaceAll('\n', '\r\n'),
    ),
  ).toBe(['// greeting', 'int greet() {', '  return hello(world);', '', '}'].join('\r\n'))
})

test('a hunk moved by an offset applies at the nearest line its lines match, as patch moves it', () => {
  const [file] = patchedFiles(patch)
  if (!file) throw new Error('the patch changes no file')
  expect(applyHunks(`// licence\n// header\n${greeting}`, file.hunks, 'moved')).toBe(
    `// licence\n// header\n${greeting.replace('hello()', 'hello(world)')}`,
  )
})

test('of two places a hunk matches, the one nearer its header wins, a later line before an earlier', () => {
  const hunks = hunksOf('@@ -3,3 +3,3 @@', ' a', '-b', '+B', ' c')
  expect(applyHunks('a\nb\nc\nx\na\nb\nc\n', hunks, 'twice')).toBe(
    'a\nb\nc\nx\na\nB\nc\n',
  )
  expect(applyHunks('x\nx\nx\na\nb\nc\na\nb\nc\n', hunks, 'twice')).toBe(
    'x\nx\nx\na\nB\nc\na\nb\nc\n',
  )
})

test('a hunk with less context before than after matches only at the file start its header names', () => {
  const atStart = hunksOf('@@ -1,3 +1,3 @@', '-first', '+changed', ' second', ' third')
  expect(applyHunks('first\nsecond\nthird\nfourth\n', atStart, 'start')).toBe(
    'changed\nsecond\nthird\nfourth\n',
  )
  expect(() => applyHunks('header\nfirst\nsecond\nthird\n', atStart, 'start')).toThrow(
    'start: the hunk @@ -1,3 +1,3 @@ does not apply',
  )
})

test('a hunk with less context after than before matches only at the file end', () => {
  const atEnd = hunksOf('@@ -2,3 +2,3 @@', ' second', ' third', '-last', '+changed')
  expect(applyHunks('first\nsecond\nthird\nlast\n', atEnd, 'end')).toBe(
    'first\nsecond\nthird\nchanged\n',
  )
  expect(() => applyHunks('first\nsecond\nthird\nlast\nfooter\n', atEnd, 'end')).toThrow(
    'end: the hunk @@ -2,3 +2,3 @@ does not apply',
  )
})

test('a hunk whose lines the source does not hold is refused', () => {
  const [file] = patchedFiles(patch)
  if (!file) throw new Error('the patch changes no file')
  expect(() =>
    applyHunks(greeting.replace('hello()', 'hi()'), file.hunks, 'Greeting.cpp'),
  ).toThrow('Greeting.cpp: the hunk @@ -2,3 +2,3 @@ does not apply')
})

test('a last line’s newline is part of it, gained or lost as diff marks it', () => {
  const gains = hunksOf(
    '@@ -1,2 +1,2 @@',
    ' a',
    '-b',
    '\\ No newline at end of file',
    '+b',
  )
  expect(applyHunks('a\nb', gains, 'gains')).toBe('a\nb\n')
  expect(applyHunks('a\r\nb', gains, 'gains')).toBe('a\r\nb\r\n')
  const loses = hunksOf(
    '@@ -1,2 +1,2 @@',
    ' a',
    '-b',
    '+b',
    '\\ No newline at end of file',
  )
  expect(applyHunks('a\nb\n', loses, 'loses')).toBe('a\nb')
  const appends = hunksOf(
    '@@ -1,2 +1,3 @@',
    ' a',
    ' b',
    '+c',
    '\\ No newline at end of file',
  )
  expect(applyHunks('a\nb\n', appends, 'appends')).toBe('a\nb\nc')
})

test('a hunk whose last line ends otherwise than the source’s is refused, as patch --fuzz=0 refuses it', () => {
  const unmarked = hunksOf('@@ -1,1 +1,2 @@', ' #pragma once', '+#include <string>')
  expect(() => applyHunks('#pragma once', unmarked, 'Other.hpp')).toThrow(
    'Other.hpp: the hunk @@ -1,1 +1,2 @@ does not apply',
  )
})

test('a patch file applies to the files below a folder', () => {
  const folder = scratch()
  mkdirSync(join(folder, 'cpp'))
  writeFileSync(join(folder, 'cpp', 'Greeting.cpp'), greeting)
  writeFileSync(join(folder, 'cpp', 'Other.hpp'), '#pragma once\n')
  applyPatchFile(patchFileOf(patch), folder)
  expect(readFileSync(join(folder, 'cpp', 'Other.hpp'), 'utf8')).toBe(
    '#pragma once\n#include <string>\n',
  )
  expect(readFileSync(join(folder, 'cpp', 'Greeting.cpp'), 'utf8')).toContain(
    'return hello(world);',
  )
})
