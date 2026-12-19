import { expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { snippetDiagnostics, tscCommand } from './check-doc-snippets'

test('TypeScript runs from its own entry however the host installed its `.bin` shim', () => {
  const root = mkdtempSync(join(tmpdir(), 'doc-snippets-'))
  try {
    const site = join(root, 'site')
    const entry = join(site, 'node_modules', 'typescript', 'bin', 'tsc')
    mkdirSync(join(site, 'node_modules', '.bin'), { recursive: true })
    mkdirSync(join(entry, '..'), { recursive: true })
    writeFileSync(entry, '')
    writeFileSync(join(site, 'node_modules', '.bin', 'tsc.exe'), '')
    expect(tscCommand([root, site], null)).toEqual([process.execPath, entry])
    expect(tscCommand([root], null)).toEqual(['tsc'])
    expect(tscCommand([root], 'C:\\tools\\tsc.cmd')).toEqual(['C:\\tools\\tsc.cmd'])
  } finally {
    rmSync(root, { recursive: true, force: true })
  }
})

test('tsc’s errors read the same whether it names a snippet whole or relative, on any line end', () => {
  const project = join(tmpdir(), 'doc-snippets', 'shared')
  const whole = join(project, 'src').replaceAll('\\', '/')
  const output = [
    `${whole}/docs__routing__1.tsx(3,5): error TS2305: Module 'one' has no exported member 'Link2'.`,
    `src/native__camera__2.ts(1,10): error TS2339: Property 'take' does not exist on type 'Camera'.`,
    '',
  ].join('\r\n')
  expect(snippetDiagnostics(output, project)).toEqual([
    {
      id: 'docs__routing__1',
      line: 3,
      code: 'TS2305',
      message: "Module 'one' has no exported member 'Link2'.",
    },
    {
      id: 'native__camera__2',
      line: 1,
      code: 'TS2339',
      message: "Property 'take' does not exist on type 'Camera'.",
    },
  ])
})
