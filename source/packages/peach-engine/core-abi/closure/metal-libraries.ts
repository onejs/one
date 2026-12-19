import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { cp, mkdir, mkdtemp, readFile, rename, rm, writeFile } from 'node:fs/promises'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { brotliDecompressSync } from 'node:zlib'

export async function bundleMetalLibraries(
  bundle: string,
  sdk: 'iphonesimulator' | 'iphoneos' | 'macosx',
  toolchainKey: string,
  packPath = join(import.meta.dir, 'dawn-metal-shaders.json.br'),
) {
  const pack = await readFile(packPath)
  const compiler = execFileSync('xcrun', ['--sdk', sdk, 'metal', '--version'], {
    windowsHide: true,
  })
  const target = {
    iphonesimulator: 'air64-apple-ios26.0-simulator',
    iphoneos: 'air64-apple-ios26.0',
    macosx: 'air64-apple-macosx27.0',
  }[sdk]
  const minor = sdk === 'macosx' ? 1 : 0
  const languageVersion = (4 << 16) | minor
  const options = ['--sdk', sdk, 'metal', `-std=metal4.${minor}`, '-target', target]
  const key = createHash('sha256')
    .update(pack)
    .update(toolchainKey)
    .update(compiler)
    .update(JSON.stringify(options))
    .digest('hex')
  const root = join(homedir(), 'builders/canvaskit/closure-native/metal-libraries')
  const cache = join(root, key)
  if (!(await Bun.file(join(cache, 'ready')).exists())) {
    const sources: string[] = JSON.parse(brotliDecompressSync(pack).toString('utf8'))
    await mkdir(root, { recursive: true })
    const work = await mkdtemp(join(root, `${key}-`))
    try {
      const libraries = join(work, 'PeachMetalLibraries')
      await mkdir(libraries)
      const pending = sources.values()
      const results = await Promise.allSettled(
        [0, 1].map(async () => {
          for (const source of pending) {
            const hash = createHash('sha256').update(source).digest('hex')
            const name = `${hash}-${languageVersion}-0`
            const input = join(work, name + '.metal')
            await writeFile(input, source)
            const compiler = Bun.spawn(
              ['xcrun', ...options, input, '-o', join(libraries, name + '.metallib')],
              { stdout: 'inherit', stderr: 'inherit', windowsHide: true },
            )
            if (await compiler.exited)
              throw new Error(`Metal compilation failed for ${hash}`)
          }
        }),
      )
      for (const result of results) {
        if (result.status === 'rejected') throw result.reason
      }
      await writeFile(join(work, 'ready'), '')
      try {
        await rename(work, cache)
      } catch (error) {
        if (!(await Bun.file(join(cache, 'ready')).exists())) throw error
      }
    } finally {
      await rm(work, { recursive: true, force: true })
    }
  }
  const destination = join(bundle, 'PeachMetalLibraries')
  await rm(destination, { recursive: true, force: true })
  await cp(join(cache, 'PeachMetalLibraries'), destination, { recursive: true })
}
