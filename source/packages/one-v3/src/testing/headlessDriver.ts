import { existsSync } from 'node:fs'
import { link, mkdir, mkdtemp, realpath, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { buildClient } from '@one/bundler/build-client'
import { frameworkFile } from '@one/bundler/framework-files'
import { modulePath } from '@one/bundler/host-paths'
import { loadOneOptions, loadProjectRoutes } from '@one/bundler/project-options'
import { virtualClock } from './clock'
import { headlessStubs, installGlobals } from './stubs'
import type { HeadlessStyles } from './headlessPage'
import type { HeadlessHost } from './headlessRuntime'
import type { Driver, OpenOptions, TraceCommit } from './types'

type HeadlessPage = {
  mount(host: HeadlessHost, styles: HeadlessStyles): Promise<Driver>
}

type HeadlessIOSBuilder = (outdir: string) => Promise<{
  entry: string
  css: string[]
  routeCss: Record<string, string[]>
}>

declare global {
  var oneHeadlessIOSMount: ((host: HeadlessHost) => Promise<Driver>) | undefined
}

export async function prepareHeadless(
  root: string,
  runtime: string | undefined,
  ios?: { build: HeadlessIOSBuilder; installWorkers(entry: string): () => void },
) {
  const renderer = runtime
    ? resolve(runtime, 'headless.cjs')
    : frameworkFile('packages/one-v3/src/testing/headlessRuntime.tsx')
  const wasmFile = runtime
    ? resolve(runtime, 'abi.wasm')
    : join(
        process.env.PEACH_CLOSURE_OUT ?? frameworkFile('scripts/tmp/peach-core-closure'),
        'wasm/abi.wasm',
      )
  const fontFile = runtime
    ? resolve(runtime, 'font.ttf')
    : frameworkFile('packages/peach-conformance/src/assets/fonts/Figtree-Regular.ttf')
  if ((!ios && !existsSync(renderer)) || !existsSync(wasmFile))
    throw new Error('one test requires --runtime <One Stage companion directory>')
  const outdir = await realpath(await mkdtemp(join(tmpdir(), 'one-test-')))
  const wallNow = performance.now.bind(performance)
  try {
    const [wasm, font, build] = await Promise.all([
      Bun.file(wasmFile)
        .arrayBuffer()
        .then((bytes) => WebAssembly.compile(bytes)),
      Bun.file(fontFile).bytes(),
      ios
        ? ios.build(outdir)
        : (async () => {
            const oneOptions = await loadOneOptions(root)
            const projectRoutes = await loadProjectRoutes(root, oneOptions)
            const build = await buildClient({
              root,
              projectRoutes,
              outdir,
              oneOptions,
              cacheKey: '0',
              headlessRuntime: renderer,
            })
            if (!build.result.success)
              throw new AggregateError(build.result.logs, 'Headless build failed')
            return build.assets
          })(),
    ])
    const files = [
      ...new Bun.Glob(ios ? '*.js' : '**/*').scanSync({ cwd: outdir, dot: true }),
    ].map(modulePath)
    const kernels = new Map(
      files
        .filter((file) => file.endsWith('.wasm'))
        .map((file) => [`/${file}`, Bun.file(join(outdir, file))]),
    )
    const global = build.css ?? []
    const byRoute = build.routeCss ?? {}
    const css = [...new Set([...global, ...Object.values(byRoute).flat()])]
    const contents = Object.fromEntries(
      await Promise.all(
        css.map(async (path) => [path, await Bun.file(join(outdir, path)).text()]),
      ),
    )
    let active = false
    return {
      async open(options: OpenOptions, trace?: (entry: TraceCommit) => void) {
        if (active) throw new Error('Only one headless app can be open at a time')
        active = true
        const globals = installGlobals()
        const clock = virtualClock({ waitForDeferredTimers: !ios })
        const stubs = headlessStubs(options, kernels)
        let instance: string | undefined
        let closeWorkers: (() => void) | undefined
        async function restore() {
          closeWorkers?.()
          globals.restore()
          active = false
          if (instance) await rm(instance, { recursive: true, force: true })
        }
        try {
          globals.set({
            ...clock.globals,
            ...stubs.globals,
            ...(ios && { BroadcastChannel: undefined }),
          })
          // keep lazy route chunks and their module state local to each open app
          instance = await mkdtemp(join(outdir, 'app-'))
          for (const file of files) {
            const path = join(instance, file)
            await mkdir(dirname(path), { recursive: true })
            await link(join(outdir, file), path)
          }
          const entry = join(instance, build.entry)
          closeWorkers = ios?.installWorkers(entry)
          const page: HeadlessPage = await import(pathToFileURL(entry).href)
          const host = {
            wasm,
            font,
            options,
            clock,
            storage: stubs.storage,
            wallNow,
            trace,
          }
          let driver: Driver
          if (ios) {
            const mount = globalThis.oneHeadlessIOSMount
            if (!mount) throw new Error('The iOS bundle did not register a test app')
            driver = await mount(host)
          } else {
            driver = await page.mount(host, { contents, global, byRoute })
          }
          let closing: Promise<void> | undefined
          async function close() {
            try {
              await driver.close()
            } finally {
              await restore()
            }
          }
          return {
            ...driver,
            close: () => (closing ??= close()),
          }
        } catch (error) {
          await restore()
          throw error
        }
      },
      close: () => rm(outdir, { recursive: true, force: true }),
    }
  } catch (error) {
    await rm(outdir, { recursive: true, force: true })
    throw error
  }
}
