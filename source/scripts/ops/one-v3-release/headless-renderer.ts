import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { statSync } from 'node:fs'
import { copyFile, mkdtemp, rm } from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import {
  headlessRuntimeArchivePrefix,
  stageRuntimeArchivePrefix,
} from '../../../packages/one-native-engine/src/nativeRelease'
import { assertJavaScriptSourceProtection } from '../../lib/javascript-source-protection'
import { stageRuntimeFiles } from './stage-runtime'

export async function bundleHeadlessRenderer(repo: string) {
  const { outputs } = await Bun.build({
    root: repo,
    entrypoints: [join(repo, 'packages/one-v3/src/testing/headlessRuntime.tsx')],
    naming: 'headless.cjs',
    format: 'cjs',
    target: 'browser',
    minify: true,
    external: ['react', 'react/jsx-runtime'],
    define: { 'process.env.NODE_ENV': 'process.env.NODE_ENV' },
  })
  const renderer = outputs[0]
  if (!renderer) throw new Error('headless renderer build emitted no JavaScript')
  return renderer
}

export function bundleStageRenderers(repo: string) {
  const extensions = [
    '.stage.ts',
    '.native.tsx',
    '.native.ts',
    '.tsx',
    '.ts',
    '.js',
    '.mjs',
    '.cjs',
  ]
  return Promise.all(
    ['development', 'production'].map(async (mode) => {
      const file = mode === 'development' ? 'runtime.dev.cjs' : 'runtime.cjs'
      const { outputs } = await Bun.build({
        root: repo,
        entrypoints: [join(repo, 'packages/one-v3/src/stage/worker.tsx')],
        naming: file,
        format: 'cjs',
        target: 'browser',
        minify: true,
        external: ['react', 'react/jsx-runtime'],
        define: {
          'process.env.NODE_ENV': JSON.stringify(mode),
          'process.env.ONE_PLATFORM': '"stage"',
        },
        plugins: [
          {
            name: 'stage-sources',
            setup(build) {
              build.onResolve({ filter: /^\.\.?\// }, ({ path, importer }) => {
                const base = resolve(dirname(importer), path)
                if (statSync(base, { throwIfNoEntry: false })?.isFile()) return
                for (const stem of [base, join(base, 'index')]) {
                  for (const extension of extensions) {
                    const file = stem + extension
                    if (statSync(file, { throwIfNoEntry: false })?.isFile())
                      return { path: file }
                  }
                }
              })
            },
          },
        ],
      })
      const artifact = outputs[0]
      if (!artifact) throw new Error(`Stage renderer build emitted no ${file}`)
      return { file, artifact }
    }),
  )
}

export async function packRuntimeCompanion(
  repo: string,
  coreArchive: string,
  output: string,
  kind: 'headless' | 'stage',
) {
  const staging = await mkdtemp(join(output, `.${kind}-runtime-`))
  try {
    const renderers =
      kind === 'stage'
        ? await bundleStageRenderers(repo)
        : [
            {
              file: 'headless.cjs',
              artifact: await bundleHeadlessRenderer(repo),
            },
          ]
    const fingerprint = createHash('sha256')
    for (const { file, artifact } of renderers) {
      assertJavaScriptSourceProtection(file, await artifact.text())
      fingerprint.update(new Uint8Array(await artifact.arrayBuffer()))
      await Bun.write(join(staging, file), artifact)
    }
    execFileSync('tar', ['-xzf', coreArchive, '-C', staging])
    await copyFile(
      join(repo, 'packages/peach-conformance/src/assets/fonts/figtree-OFL.txt'),
      join(staging, 'font-license.txt'),
    )
    const files = [...stageRuntimeFiles, 'font-license.txt']
    for (const file of files)
      fingerprint.update(await Bun.file(join(staging, file)).bytes())
    const prefix =
      kind === 'stage' ? stageRuntimeArchivePrefix : headlessRuntimeArchivePrefix
    const name = prefix + fingerprint.digest('hex').slice(0, 16) + '.tgz'
    const archive = join(output, name)
    execFileSync('tar', [
      '-czf',
      archive,
      '-C',
      staging,
      ...files,
      ...renderers.map(({ file }) => file),
    ])
    return archive
  } finally {
    await rm(staging, { recursive: true, force: true })
  }
}
