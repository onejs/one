import { watch, type FSWatcher } from 'node:fs'
import { mkdir, mkdtemp, rm } from 'node:fs/promises'
import { createRequire } from 'node:module'
import { basename, dirname, join, resolve } from 'node:path'
import { emitKeypressEvents } from 'node:readline'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { parseArgs } from 'node:util'
import { createDOMBundle } from '@one/bundler/dom-bundle'
import { findProjectModule } from '@one/bundler/module-resolver'
import { watchTypedRoutes } from '@one/bundler/typed-routes'
import { createNativeDevRoutes, createNativeDevServer } from '@one/native-engine/server'
import { isOneFramework } from '../../../contrast-bundler/src/oneFramework'
import { coreNativeCompiler } from '../../../one-native-engine/src/nativeCompiler'
import { generateNativeApp } from '../../../one-v3/src/build/iosApp'
import { macCoreCompiler } from '../macos/compiler'
import { nativeBundleOptions } from '../native/bundle-options'
import type { CompilerPlugin } from '@one/bundler'

const repo = resolve(import.meta.dirname, '../../../..')
const daemonPort = 8081

type DaemonProject = { port: number; bundleId: string; root: string }

async function oneDaemonTools(oneRoot: string) {
  const [ipc, utils]: [
    {
      isDaemonRunning(): Promise<boolean>
      registerWithDaemon(project: DaemonProject): Promise<string>
      unregisterFromDaemon(id: string): Promise<void>
      writeServerFile(project: DaemonProject & { pid: number }): void
      removeServerFile(root: string): void
    },
    { getBundleIdFromConfig(root: string): string | undefined },
  ] = await Promise.all([
    import(pathToFileURL(join(oneRoot, 'dist/esm/daemon/ipc.mjs')).href),
    import(pathToFileURL(join(oneRoot, 'dist/esm/daemon/utils.mjs')).href),
  ])
  return { ...ipc, getBundleIdFromConfig: utils.getBundleIdFromConfig }
}

type CoreDevOptions = {
  entry?: string
  root?: string
  platform: 'ios' | 'macos' | 'android' | 'windows'
  cacheDir: string
  bun?: string
  dependencyRoot?: string
  macFacades?: ReadonlyMap<string, string>
  plugins?: CompilerPlugin[]
  watchRoutes?: boolean
  rebuildNativeHost?: () => Promise<void>
}

// the native app's generated entry, route watching, compiler and DOM bundle, shared by
// the standalone native dev server and the native routes One's dev server mounts
async function prepareCoreDev(options: CoreDevOptions & { daemonPort?: boolean }) {
  const root = resolve(options.root ?? repo)
  if (!options.entry && !options.root)
    throw new Error('provide an entry or a project root')
  const generateApp = (root: string, output: string) =>
    generateNativeApp(root, output, {
      platform: options.platform,
      ...(options.platform === 'windows' && { reactNative: false, development: true }),
    })
  await mkdir(options.cacheDir, { recursive: true })
  const generated = options.entry
    ? undefined
    : await mkdtemp(resolve(options.cacheDir, options.platform + '-app-'))
  let typedRoutes: ReturnType<typeof watchTypedRoutes> | undefined
  let routes: FSWatcher | undefined
  let regeneratePeach: (() => Promise<void>) | undefined
  const schemas = new Map<string, FSWatcher>()
  const cleanup = () => {
    routes?.close()
    typedRoutes?.close()
    for (const watcher of schemas.values()) watcher.close()
    return generated && rm(generated, { recursive: true, force: true })
  }
  try {
    const app = generated ? await generateApp(root, generated) : undefined
    const require = createRequire(join(root, 'package.json'))
    // only One 2's daemon port shares its tools
    const one =
      options.platform === 'ios' &&
      app &&
      options.daemonPort &&
      require('one/package.json')
    const oneRoot =
      one && !isOneFramework(one.name, one.version)
        ? dirname(require.resolve('one/package.json'))
        : undefined
    const entry = app?.entry ?? options.entry
    if (!entry) throw new Error('missing native entry')
    if (app && options.watchRoutes !== false) {
      const { projectRoutes } = app
      const routeDirectory = projectRoutes.directory
      const types = watchTypedRoutes({
        root,
        projectRoutes,
        platform: options.platform,
        router: app.options.router,
        app: app.options.app,
        onFiles(files) {
          const directories = new Set(
            [...files]
              .filter((file) => !file.startsWith(routeDirectory + '/'))
              .map(dirname),
          )
          for (const [directory, watcher] of schemas) {
            if (directories.has(directory)) continue
            watcher.close()
            schemas.delete(directory)
          }
          for (const directory of directories) {
            if (schemas.has(directory)) continue
            schemas.set(
              directory,
              watch(directory, (event, filename) => {
                if (filename)
                  types.changed(resolve(directory, filename), event === 'rename')
                else types.schedule()
              }),
            )
          }
        },
      })
      typedRoutes = types
      let routeChanges = Promise.resolve()
      routes = watch(routeDirectory, { recursive: true }, (event, filename) => {
        const file = filename && resolve(routeDirectory, filename)
        if (file && (file === types.output || !projectRoutes.watches(file))) return
        routeChanges = routeChanges
          .then(async () => {
            const reloaded = await projectRoutes.reload(file || undefined)
            const structural = reloaded || !file || event === 'rename'
            if (structural) {
              if (generated) await generateApp(root, generated)
              await regeneratePeach?.()
              types.schedule()
            } else if (/\.[cm]?[jt]sx?$/.test(file)) types.schedule(file)
          })
          .catch((error: unknown) =>
            console.error('could not regenerate the native entry', error),
          )
      })
    }
    const compiler = coreNativeCompiler({
      root,
      platform: options.platform,
      mode: 'development',
      routerRoot: app?.routerRoot,
      oneOptions: app?.options,
      dependencyRoot: options.dependencyRoot,
    })
    const dom =
      app && createDOMBundle(root, app.options, 'development', app.projectRoutes)
    // react devtools loads only when the project installs it; `devtools: true` requires it
    const reactDevtools =
      options.platform === 'ios' && app?.options.devtools !== false
        ? findProjectModule(options.dependencyRoot ?? repo, 'react-devtools-core')
        : undefined
    if (options.platform === 'ios' && app?.options.devtools === true && !reactDevtools)
      throw new Error('Install react-devtools-core to use iOS developer tools')
    return {
      app,
      oneRoot,
      cleanup,
      setRegeneratePeach(regenerate: () => Promise<void>) {
        regeneratePeach = regenerate
      },
      engine: {
        ...options,
        root,
        entry: resolve(entry),
        editor:
          typeof app?.options.devtools === 'object'
            ? app.options.devtools.editor
            : undefined,
        reactDevtools,
        ...compiler,
        plugins: [
          ...(dom ? [dom.native] : []),
          ...(compiler.plugins ?? []),
          ...(options.platform === 'macos' && app
            ? [macCoreCompiler(repo, options.dependencyRoot ?? root, options.macFacades)]
            : []),
          ...(options.plugins ?? []),
        ],
        serveDOM: dom?.serve,
        nativeApp: (app?.options.native || undefined)?.app,
      },
    }
  } catch (error) {
    await cleanup()
    throw error
  }
}

export async function createCoreDevRoutes(
  options: CoreDevOptions & { serverUrl: string },
) {
  const core = await prepareCoreDev(options)
  try {
    // each engine starts with its first request, so a simulator never waits for a device's
    const routes = createNativeDevRoutes({ ...core.engine, serverUrl: options.serverUrl })
    core.setRegeneratePeach(routes.regeneratePeach)
    const { close } = routes
    routes.close = async () => {
      try {
        await close()
      } finally {
        await core.cleanup()
      }
    }
    return routes
  } catch (error) {
    await core.cleanup()
    throw error
  }
}

export async function createCoreDevServer(
  options: CoreDevOptions & { port?: number; host?: string },
) {
  const core = await prepareCoreDev({
    ...options,
    daemonPort: options.port === daemonPort,
  })
  const { app, oneRoot, cleanup } = core
  let detachDaemon: (() => Promise<void>) | undefined
  try {
    const tools = oneRoot ? await oneDaemonTools(oneRoot) : undefined
    const daemon = (await tools?.isDaemonRunning()) ? tools : undefined
    const server = await createNativeDevServer({
      ...core.engine,
      port: daemon ? 0 : options.port,
      host: daemon ? '127.0.0.1' : options.host,
    })
    core.setRegeneratePeach(server.regeneratePeach)
    const bundleURL = new URL('/native.bundle', server.url)
    if (daemon && app) {
      const { root } = core.engine
      const { native } = app.options
      const bundleId =
        (native && native.app?.ios?.bundleId) ||
        daemon.getBundleIdFromConfig(root) ||
        basename(root)
      const registration = { root, bundleId, port: Number(bundleURL.port) }
      try {
        const id = await daemon.registerWithDaemon(registration)
        detachDaemon = async () => {
          try {
            await daemon.unregisterFromDaemon(id)
          } finally {
            daemon.removeServerFile(root)
          }
        }
        daemon.writeServerFile({ ...registration, pid: process.pid })
      } catch (error) {
        await Promise.allSettled([detachDaemon?.(), server.close()])
        throw error
      }
      bundleURL.hostname = options.host ?? '127.0.0.1'
      bundleURL.port = String(daemonPort)
      bundleURL.searchParams.set('app', bundleId)
    }
    return {
      ...server,
      bundleURL: bundleURL.href,
      async close() {
        try {
          await server.close()
        } finally {
          try {
            await detachDaemon?.()
          } finally {
            await cleanup()
          }
        }
      },
    }
  } catch (error) {
    await cleanup()
    throw error
  }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const { values } = parseArgs({
    options: {
      entry: { type: 'string' },
      root: { type: 'string' },
      platform: { type: 'string', default: 'ios' },
      cache: { type: 'string' },
      port: { type: 'string' },
      host: { type: 'string', default: '127.0.0.1' },
      bun: { type: 'string' },
      config: { type: 'string' },
    },
  })
  const config =
    values.config && (await nativeBundleOptions(values.config, values.root ?? repo))
  const root = config ? config.projectRoot : values.root
  if (
    !values.cache ||
    (!values.entry && !root) ||
    (values.platform !== 'ios' &&
      values.platform !== 'macos' &&
      values.platform !== 'android' &&
      values.platform !== 'windows')
  )
    throw new Error(
      'expected --entry or --root, --cache and --platform ios|macos|android|windows',
    )
  const hostBun = pathToFileURL(join(repo, 'scripts/ops/one-v3-release/host-bun.ts'))
  const {
    enterOneBun,
  }: typeof import('../../../../scripts/ops/one-v3-release/host-bun') = await import(
    hostBun.href
  )
  await enterOneBun()
  const port = Number(
    process.env.ONE_FORCE_PORT ?? values.port ?? process.env.ONE_PORT ?? daemonPort,
  )
  if (!Number.isInteger(port) || port < 0 || port > 65535) throw new Error('invalid port')
  const server = await createCoreDevServer({
    entry: values.entry,
    root,
    cacheDir: values.cache,
    platform: values.platform,
    port,
    host: values.host,
    bun: values.bun,
    plugins: config ? config.plugins : undefined,
  })
  console.log(server.bundleURL)
  const input = process.stdin
  const terminal = input.isTTY
  const restore = () => {
    if (terminal) input.setRawMode(false)
  }
  let closing = false
  const close = () => {
    if (closing) return
    closing = true
    restore()
    void server.close().then(
      () => process.exit(0),
      (error: unknown) => {
        console.error(error)
        process.exit(1)
      },
    )
  }
  process.once('SIGTERM', close)
  process.once('SIGINT', close)
  if (terminal) {
    console.log('Ctrl+R reloads connected apps')
    emitKeypressEvents(input)
    input.setRawMode(true)
    input.unref()
    process.once('exit', restore)
    process.on('SIGCONT', () => input.setRawMode(true))
    input.on('keypress', (_, key: { ctrl?: boolean; name?: string }) => {
      if (!key?.ctrl) return
      if (key.name === 'r') server.reload()
      if (key.name === 'c') close()
      if (key.name === 'z') {
        restore()
        process.kill(process.pid, 'SIGTSTP')
      }
    })
  }
}
