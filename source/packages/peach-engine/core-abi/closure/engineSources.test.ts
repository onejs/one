import { afterEach, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import { engineSources, peachSimulatorSources } from './engineSources'

const folders: string[] = []
afterEach(() => {
  for (const folder of folders.splice(0)) rmSync(folder, { recursive: true, force: true })
})

function nativeTree(files: readonly string[]) {
  const native = mkdtempSync(join(tmpdir(), 'peach-engine-sources-'))
  folders.push(native)
  for (const file of files) {
    mkdirSync(dirname(join(native, file)), { recursive: true })
    writeFileSync(join(native, file), '')
  }
  return native
}

test('engine sources are named by their `/` path below native and skip the markdown core on every host', () => {
  const native = nativeTree([
    'core/layout.cpp',
    'core/markdown/one_markdown.cpp',
    'text/core_text_inline.cpp',
    'third_party/yoga/yoga.cpp',
    'peach/animation/rive_host.cpp',
    'shell/runtime_core.cpp',
  ])
  expect(engineSources(native)).toEqual(['core/layout.cpp', 'text/core_text_inline.cpp'])
})

test('the simulator sources skip its own markdown core and the standalone wasm sources', () => {
  const native = nativeTree([
    'peach/animation/rive_host.cpp',
    'peach/core/markdown/one_markdown.cpp',
    'peach/frame/frame_driver_wasm.cpp',
    'shell/runtime_core.cpp',
  ])
  expect(peachSimulatorSources(native).sort()).toEqual([
    'peach/animation/rive_host.cpp',
    'shell/runtime_core.cpp',
  ])
})
