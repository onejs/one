import { expect, test } from 'bun:test'
import {
  mkdirSync,
  mkdtempSync,
  readFileSync,
  realpathSync,
  writeFileSync,
} from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { removeRetryingSync } from '@one/bundler/host-files'
import { emitRepoDeclarationGraph } from './emit-repo-declaration-graph'

test('a root and the module it imports emit declarations joined by a `/` specifier on every host', async () => {
  const repository = realpathSync(mkdtempSync(join(tmpdir(), 'declaration-graph-')))
  try {
    writeFileSync(
      join(repository, 'tsconfig.json'),
      JSON.stringify({
        compilerOptions: {
          strict: true,
          target: 'esnext',
          module: 'preserve',
          moduleResolution: 'bundler',
        },
      }),
    )
    mkdirSync(join(repository, 'src', 'shared'), { recursive: true })
    writeFileSync(
      join(repository, 'src', 'index.ts'),
      "export { greeting } from './shared/greeting'\n",
    )
    writeFileSync(
      join(repository, 'src', 'shared', 'greeting.ts'),
      "export const greeting: string = 'hello'\n",
    )
    const output = join(repository, 'types')
    const { files, inputs } = await emitRepoDeclarationGraph({
      repository,
      output,
      roots: ['src/index.ts'],
    })
    expect(files).toEqual([
      join(output, 'src', 'index.d.ts'),
      join(output, 'src', 'shared', 'greeting.d.ts'),
    ])
    expect(inputs.map((file) => file.slice(repository.length))).toEqual([
      '/src/index.ts',
      '/src/shared/greeting.ts',
    ])
    expect(readFileSync(join(output, 'src', 'index.d.ts'), 'utf8')).toContain(
      'from "./shared/greeting.js"',
    )
  } finally {
    removeRetryingSync(repository, { recursive: true, force: true })
  }
}, 60_000)
