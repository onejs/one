import { afterAll, expect, test } from 'bun:test'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { openEditor } from './openEditor'

const folder = mkdtempSync(join(tmpdir(), 'one-open-editor-'))
afterAll(() => rmSync(folder, { recursive: true, force: true }))

test('an editor starts with its window shown, which windowsHide would start hidden on Windows', () => {
  const file = join(folder, 'Home.tsx')
  writeFileSync(file, '')
  const starts: unknown[] = []
  openEditor(`${file}:3:5`, 'notepad++', (command, args, options) => {
    starts.push({ command, args, options })
    return { on: () => undefined, kill: () => true }
  })
  expect(starts).toEqual([
    {
      command: 'notepad++',
      args: ['-n3', '-c5', file],
      options: { stdio: 'inherit', windowsHide: false },
    },
  ])
})
