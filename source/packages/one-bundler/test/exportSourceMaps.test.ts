import { expect, test } from 'bun:test'
import { mkdtemp, readdir, rm } from 'node:fs/promises'
import { SourceMap } from 'node:module'
import { join, resolve } from 'node:path'

test('one export opts into separate maps for final browser and worker chunks', async () => {
  const cli = resolve(import.meta.dir, '../../one-v3/bin/one.js')
  const root = await mkdtemp(resolve(import.meta.dir, 'export-'))
  const out = join(root, 'dist/client')
  async function run(...flags: string[]) {
    const result = Bun.spawnSync(
      [process.execPath, cli, 'export', '--outdir', 'dist/client', ...flags],
      { cwd: root },
    )
    if (result.exitCode) throw new Error(result.stderr.toString())
    return readdir(out, { recursive: true })
  }
  try {
    await Bun.write(
      join(root, 'app/index+spa.tsx'),
      `export default function Home() {
  const start = () => new Worker(new URL('../worker.ts', import.meta.url), { type: 'module' })
  return <button onClick={start}>Start worker</button>
}`,
    )
    await Bun.write(
      join(root, 'worker.ts'),
      `self.onmessage = async () => {
  const data = await import('./data')
  postMessage(data.value)
}`,
    )
    await Bun.write(join(root, 'data.ts'), 'export const value: string = "worker data"')
    expect((await run()).filter((file) => file.endsWith('.map'))).toEqual([])
    await rm(out, { recursive: true })
    const files = await run('--sourcemap')
    const scripts = files.filter((file) => file.endsWith('.js'))
    expect(scripts.filter((file) => file.startsWith('c/')).length).toBeGreaterThan(1)
    expect(scripts.some((file) => file.includes('one-worker-chunk-'))).toBe(true)
    expect(files.filter((file) => file.endsWith('.map')).sort()).toEqual(
      scripts.map((file) => file + '.map').sort(),
    )
    const traced = new Set<string>()
    for (const file of scripts) {
      const code = await Bun.file(join(out, file)).text()
      expect(code).not.toContain('sourceMappingURL=')
      const map = await Bun.file(join(out, file + '.map')).json()
      expect(map.version).toBe(3)
      expect(map.mappings.length).toBeGreaterThan(0)
      for (const [marker, source, line] of [
        ['Start worker', 'index+spa.tsx', 2],
        ['postMessage(', 'worker.ts', 2],
        ['worker data', 'data.ts', 0],
      ] as const) {
        if (!code.includes(marker) || !map.sources.some((s: string) => s?.endsWith(source)))
          continue
        const lines = code.slice(0, code.indexOf(marker)).split('\n')
        const entry = new SourceMap(map).findEntry(lines.length - 1, lines.at(-1)!.length)
        if (!('originalSource' in entry)) throw new Error('Missing mapping for ' + marker)
        expect(entry.originalSource).toEndWith(source)
        expect(entry.originalLine).toBe(line)
        traced.add(source)
      }
    }
    expect(traced.size).toBe(3)
  } finally {
    await rm(root, { recursive: true, force: true })
  }
}, 60000)
