import { afterEach, beforeEach, expect, test } from 'bun:test'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  rmSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { iosAppDebugFiles, pruneIOSAppDebugFiles } from './iosAppShell'

let output: string
beforeEach(() => {
  output = mkdtempSync(join(tmpdir(), 'one-debug-files-'))
})
afterEach(() => rmSync(output, { recursive: true, force: true }))

const uuid = (build: number) => `0000000${build}-AAAA-BBBB-CCCC-DDDDDDDDDDDD`

// build n finished n seconds after the epoch.
function build(n: number) {
  const { maps, symbols } = iosAppDebugFiles(output, uuid(n))
  writeFileSync(maps, '{}')
  mkdirSync(join(symbols, 'Contents/Resources/DWARF'), { recursive: true })
  for (const path of [maps, symbols]) utimesSync(path, n, n)
}

const kept = () =>
  [1, 2, 3, 4, 5, 6, 7, 8, 9].filter((n) => {
    const { maps, symbols } = iosAppDebugFiles(output, uuid(n))
    expect(existsSync(maps)).toBe(existsSync(symbols))
    return existsSync(maps)
  })

test('keeps the debug files of the five newest builds', () => {
  for (let n = 1; n <= 9; n++) build(n)
  pruneIOSAppDebugFiles(output, uuid(9))
  expect(kept()).toEqual([5, 6, 7, 8, 9])
})

test('keeps the current build whatever its time says', () => {
  for (let n = 1; n <= 9; n++) build(n)
  pruneIOSAppDebugFiles(output, uuid(1))
  expect(kept()).toEqual([1, 6, 7, 8, 9])
})

test('leaves everything else in the output directory', () => {
  const others = ['App.app', 'OneNativeSymbols-notes.txt', 'app-shell-signing.json']
  for (const name of others) writeFileSync(join(output, name), '')
  for (let n = 1; n <= 9; n++) build(n)
  pruneIOSAppDebugFiles(output, uuid(9))
  expect(readdirSync(output)).toEqual(expect.arrayContaining(others))
})
