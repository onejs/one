#!/usr/bin/env bun
import { existsSync } from 'node:fs'
import { cp, mkdir, readdir, readFile, rm, writeFile } from 'node:fs/promises'
import { pathToFileURL } from 'node:url'
import { bunExecutable } from '@one/bundler/bun-process'
import { frameworkFile, frameworkModule } from '@one/bundler/framework-files'
import { dirname, join, relative, resolve } from '@one/bundler/host-paths'
import {
  androidBuildFlags,
  iosReleaseSelection,
  macBuildFlags,
  oneCommandUsage,
  oneErrorMessage,
  parseOneArguments,
  windowsBuildFlags,
} from '../../one-v3/src/cli/cliArguments'
import {
  requireAndroidCompilerHost,
  requireLinuxReleaseHost,
  requireWindowsReleaseHost,
} from './nativeHosts'
import type { StandaloneCli } from './cliUpgrade'
import type { NativeDevTarget } from './devTarget'

type OneRelease = {
  root: URL
  copyTypes(destination: string): Promise<void>
  metadata: { version: string } | StandaloneCli
}

// editors, the type checker, and coding agents read declarations and bundled docs
// from the project, so an app needs neither package.json nor node_modules
async function materializeTypes(root: string, release: OneRelease) {
  const types = join(root, '.one/types')
  const stamp = await readFile(new URL('types/stamp', release.root), 'utf8')
  const docsSource = new URL('docs', release.root)
  const docs = join(root, '.one/docs')
  if (
    !existsSync(join(types, 'stamp')) ||
    (await readFile(join(types, 'stamp'), 'utf8')) !== stamp
  ) {
    await rm(types, { recursive: true, force: true })
    await release.copyTypes(types)
    if (existsSync(docsSource)) {
      await rm(docs, { recursive: true, force: true })
      await cp(docsSource, docs, { recursive: true })
    }
    await writeFile(join(root, '.one/.gitignore'), '*\n')
  } else if (existsSync(docsSource) && !existsSync(docs)) {
    await cp(docsSource, docs, { recursive: true })
  }
  if (!existsSync(join(root, 'tsconfig.json')))
    await writeFile(
      join(root, 'tsconfig.json'),
      JSON.stringify({ extends: './.one/types/tsconfig/app.json' }, null, 2) + '\n',
    )
}

const defaultPort = 3000
const sourceDevCompiler = pathToFileURL(
  frameworkFile('packages/peach-engine/core-abi/apple/dev.ts'),
)

function printServerUrl(url: URL) {
  const address = new URL(url)
  if (address.hostname === '0.0.0.0') address.hostname = '127.0.0.1'
  if (address.hostname === '[::]') address.hostname = '[::1]'
  console.log(address.href)
}

type Invocation = Exclude<ReturnType<typeof parseOneArguments>, { help: string }>

export async function runOne(
  args: string[],
  release?: OneRelease,
  publishUpdateFromSource?: (args: string[]) => Promise<unknown>,
) {
  try {
    if (process.send && args[0] === 'one:postcss') {
      const { runPostcssWorker } = await import('@one/bundler/postcss')
      await runPostcssWorker(args.slice(1))
      return
    }
    const invocation = parseOneArguments(args)
    if (invocation.help !== undefined) {
      console.log(invocation.help)
      return
    }
    await runCommand(invocation, release, publishUpdateFromSource)
  } catch (error) {
    console.error(oneErrorMessage(error))
    process.exitCode = 1
  }
}

async function runCommand(
  { command, values, positionals, commandArgs }: Invocation,
  release?: OneRelease,
  publishUpdateFromSource?: (args: string[]) => Promise<unknown>,
) {
  const root = resolve(values.root)
  const releaseRoot = release?.root
  const metadata = release?.metadata
  if (command === 'version') {
    console.log(`one v${metadata?.version ?? '0.0.0-dev'}`)
    return
  }
  if (command === 'upgrade') {
    const { runOneUpgrade } = await import('./cliUpgrade')
    await runOneUpgrade(values, metadata && 'channel' in metadata ? metadata : undefined)
    return
  }
  if (command === 'updates') {
    if (publishUpdateFromSource) {
      await publishUpdateFromSource(commandArgs)
    } else {
      const { runNativeUpdatePublish } = await import('./nativeRelease')
      process.exitCode = await runNativeUpdatePublish(root, releaseRoot, commandArgs)
    }
    return
  }
  if (command === 'generate') {
    const { generateFramework } = await import('../../one-v3/src/build/generate')
    const result = await generateFramework({ root })
    const count = result.routes.length
    const directory = relative(root, dirname(result.swift))
    console.log(`Generated ${count} ${count === 1 ? 'route' : 'routes'} in ${directory}`)
    return
  }
  if (command === 'release') {
    iosReleaseSelection(values)
    const { nativeBuildPackages, runNativeBuild, runNativeProgram } =
      await import('./nativeRelease')
    const { entry, runtime } = await nativeBuildPackages(root, releaseRoot, 'ios')
    const options = [...commandArgs]
    if (!values['device-app']) {
      const app = runNativeBuild(
        root,
        entry,
        'ios',
        runtime ? ['--runtime', runtime] : [],
      )
      options.unshift('--device-app', app)
    }
    const output = runNativeProgram(
      process.cwd(),
      [join(dirname(entry), '../dist/ios-release.js'), ...options],
      'iOS release failed',
    )
    if (output) console.log(output)
    return
  }
  if (command === 'profile') {
    const { profileNative } = await import('../../one-v3/src/profiling/perfNative')
    process.exitCode = await profileNative(values)
    return
  }
  if (command === 'diagnose') {
    const { runDiagnoseNative } =
      await import('../../one-v3/src/profiling/diagnoseNative')
    process.exitCode = await runDiagnoseNative(values)
    return
  }
  const releaseFlags: readonly (
    | (typeof macBuildFlags)[number]
    | (typeof androidBuildFlags)[number]
  )[] =
    command !== 'build'
      ? []
      : values.target === 'macos'
        ? macBuildFlags
        : values.target === 'android' || values.target === 'android-x86_64'
          ? androidBuildFlags
          : values.target === 'windows'
            ? windowsBuildFlags
            : []
  const misplaced =
    values['package-only'] !== undefined && releaseFlags !== macBuildFlags
      ? 'package-only'
      : [...macBuildFlags, ...androidBuildFlags].find(
          (name) =>
            values[name] !== undefined &&
            !releaseFlags.includes(name) &&
            !(command === 'dev' && name === 'provisioning-profile'),
        )
  if (misplaced)
    throw new Error(
      `--${misplaced} does not apply to one ${command}${values.target ? ` --target ${values.target}` : ''}`,
    )
  const reactCompiler = values['react-compiler']
  if (reactCompiler !== undefined) {
    if (reactCompiler !== 'warn' && reactCompiler !== 'error')
      throw new Error('--react-compiler must be warn or error')
  }
  if (command === 'create') {
    const template = values.template ?? 'default'
    const [destination] = positionals
    if (!destination) throw new Error(oneCommandUsage(command))
    if (template !== 'default' && template !== 'stage')
      throw new Error('one create --template must be default or stage')
    if (!release) throw new Error('one create requires the installed framework')
    const root = resolve(destination)
    if (existsSync(root) && (await readdir(root)).length)
      throw new Error(`Choose an empty directory. ${root} already contains files.`)
    const stage =
      template === 'stage' ? await import('@one/bundler/web-stage') : undefined
    const runtime = values.runtime
      ? resolve(values.runtime)
      : stage &&
        (await (await import('./nativeRelease')).installWebRuntime(release.root, 'stage'))
    if (stage && runtime) stage.resolveStageRuntime(runtime)
    await cp(
      new URL(template === 'stage' ? 'starter-stage' : 'starter', release.root),
      root,
      { recursive: true, force: false },
    )
    if (stage && runtime) {
      const target = join(root, stage.stageRuntimeDirectory)
      await mkdir(target, { recursive: true })
      await Promise.all(
        stage.stageRuntimeFiles.map((file) =>
          cp(join(runtime, file), join(target, file)),
        ),
      )
    }
    await materializeTypes(root, release)
    await writeFile(
      join(root, '.gitignore'),
      '/.one/\n/dist/\n/generated/\n/node_modules/\n',
    )
    if (values.framework)
      await writeFile(
        join(root, 'package.json'),
        JSON.stringify(
          {
            name: 'one-app',
            private: true,
            type: 'module',
            scripts: {
              dev: 'one dev',
              build: 'one build',
              serve: 'one serve',
              check: 'one check',
              test: 'one test',
              verify: 'one verify',
            },
            dependencies: { one: values.framework },
          },
          null,
          2,
        ) + '\n',
      )
    const directory = /^[\w./-]+$/.test(destination)
      ? destination
      : "'" + destination.replaceAll("'", "'\\''") + "'"
    const enter = directory.startsWith('-') ? 'cd -- ' : 'cd '
    const cd = root === process.cwd() ? '' : `  ${enter}${directory}\n`
    console.log(`Created ${destination}\n\n${cd}  one dev`)
    return
  }
  if (command === 'data') {
    const [{ runData }, { loadOneOptions }] = await Promise.all([
      import('../../one-v3/src/data/cli'),
      import('@one/bundler/project-options'),
    ])
    if (releaseRoot) {
      const path = frameworkModule('packages/one-v3/src/data/index')
      Bun.plugin({
        name: 'one:data',
        setup(build) {
          build.onResolve({ filter: /^one\/data$/ }, () => ({ path }))
        },
      })
    }
    const config = await loadOneOptions(root)
    await runData(root, positionals, values, config.data)
    return
  }
  if (command === 'feedback') {
    const { feedbackCommand } = await import('./feedbackCommand')
    await feedbackCommand(root, positionals, values)
    return
  }
  if (command === 'mcp') {
    const { runMcpServer } = await import('./mcpServer')
    await runMcpServer({ root, releaseRoot })
    return
  }
  if (command === 'capture') {
    const { captureCommand } = await import('./capture')
    process.exitCode = await captureCommand({
      ...values,
      bundleId: values['bundle-id'],
      root,
      path: positionals[0],
    })
    return
  }
  if (command === 'test' || command === 'verify') {
    const { testCommand, verifyCommand } = await import('./testCommands')
    const run = command === 'verify' ? verifyCommand : testCommand
    process.exitCode = await run(
      {
        ...values,
        bundleId: values['bundle-id'],
        root,
        paths: positionals,
      },
      releaseRoot,
    )
    return
  }
  if (release && ['check', 'dev', 'build', 'export'].includes(command))
    await materializeTypes(root, release)
  if (command === 'check') {
    const { runCheck } = await import('../../one-v3/src/check')
    process.exitCode = await runCheck({ ...values, root, reactCompiler })
    return
  }
  const target = command === 'dev' ? values.target : undefined
  const devTarget =
    target === 'ios-simulator' ||
    target === 'macos' ||
    target === 'ios' ||
    target === 'android' ||
    target === 'windows'
      ? target
      : undefined
  if (target !== undefined && !devTarget) throw new Error(oneCommandUsage('dev'))
  const androidDev = devTarget === 'android'
  if (androidDev) requireAndroidCompilerHost()
  else if (devTarget === 'windows') requireWindowsReleaseHost()
  else if (devTarget && (process.platform !== 'darwin' || process.arch !== 'arm64'))
    throw new Error('Native development requires an Apple Silicon Mac with Xcode')
  if (
    devTarget === 'ios-simulator' &&
    !Bun.spawnSync(['xcrun', '--find', 'simctl'], {
      stdout: 'ignore',
      stderr: 'ignore',
      windowsHide: true,
    }).success
  )
    throw new Error('Install Xcode and select it in Xcode Settings under Locations')
  if (
    command === 'dev' &&
    values.device &&
    devTarget !== 'ios-simulator' &&
    devTarget !== 'ios' &&
    !androidDev
  )
    throw new Error('--device requires --target ios, ios-simulator or android')
  if (command === 'dev' && values['provisioning-profile'] && devTarget !== 'ios')
    throw new Error('--provisioning-profile requires --target ios')
  process.chdir(root)
  const requestedWebTarget =
    values.runtime === undefined &&
    (values.target === 'node' || values.target === 'bun' || values.target === 'workerd')
      ? values.target
      : undefined
  if (
    (values.target !== undefined || values.runtime !== undefined) &&
    !requestedWebTarget &&
    !devTarget
  ) {
    const { target, runtime, outdir } = values
    const {
      isNativeBuildTarget,
      nativeBuildPackages,
      runNativeBuild,
      setNativeBuildEnvironment,
    } = await import('./nativeRelease')
    if (command !== 'build' || !isNativeBuildTarget(target))
      throw new Error(oneCommandUsage('build'))
    if (target === 'linux' && !runtime) requireLinuxReleaseHost()
    if (target === 'windows') requireWindowsReleaseHost()
    // simulator and emulator builds are the fast dev loop; a release build refuses code
    // that reads a member or export that does not exist
    if (
      target !== 'ios-simulator' &&
      target !== 'android-x86_64' &&
      existsSync(join(root, 'tsconfig.json'))
    ) {
      const platform = setNativeBuildEnvironment(target)
      const { missingMembers } = await import('../../one-v3/src/check')
      const errors = await missingMembers(root, platform)
      if (errors.length) {
        for (const { file, line, column, message } of errors)
          console.error(`${file}:${line}:${column} ${message}`)
        throw new Error(
          `one build stopped: the app reads ${errors.length} member${errors.length === 1 ? '' : 's'} or export${errors.length === 1 ? '' : 's'} that do not exist`,
        )
      }
    }
    const { entry, runtime: resolvedRuntime } = await nativeBuildPackages(
      root,
      releaseRoot,
      target,
      runtime,
    )
    const options = [
      ...(resolvedRuntime ? ['--runtime', resolvedRuntime] : []),
      ...(outdir ? ['--out', outdir] : []),
    ]
    for (const name of releaseFlags) {
      const value = values[name]
      if (value !== undefined) options.push('--' + name, value)
    }
    if (values['package-only']) options.push('--package-only')
    const started = performance.now()
    const app = runNativeBuild(root, entry, target, options)
    console.log(
      `Built ${target} · ${relative(process.cwd(), app)} · ${Math.round(performance.now() - started)} ms`,
    )
    if (target === 'ios-simulator')
      console.log(
        'Drag the .app onto a running iOS Simulator, or run `one dev --target ios-simulator` for development.',
      )
    return
  }
  if (command === 'build' || command === 'export') {
    process.env.NODE_ENV = 'production'
    const { buildApp, exportStaticApp } = await import('@one/bundler/build-app')
    const options = {
      root,
      outdir: resolve(values.outdir ?? (command === 'export' ? 'dist/static' : 'dist')),
      basePath: values['base-path'],
      cacheKey: String(Date.now()),
    }
    if (command === 'export') {
      const exported = await exportStaticApp({ ...options, sourcemap: values.sourcemap })
      console.log(`Exported web · ${relative(root, exported) || '.'}`)
    } else {
      const started = performance.now()
      await buildApp({ ...options, target: requestedWebTarget ?? 'bun' })
      console.log(
        `Built web · ${relative(root, options.outdir) || '.'} · ${Math.round(performance.now() - started)} ms`,
      )
    }
    return
  }

  if (command === 'serve') {
    process.env.NODE_ENV = 'production'
    const serveMeta = join(resolve(values.outdir ?? 'dist'), 'server/serve.json')
    const skipEnv = await readFile(serveMeta, 'utf8')
      .then((text) => JSON.parse(text).skipEnv === true)
      .catch(() => false)
    if (!skipEnv) {
      const { readEnvironmentFiles } = await import('@one/bundler/project-environment')
      Object.assign(process.env, readEnvironmentFiles(root, 'production'))
    }
  }
  const configuredPort =
    values.port ??
    (command === 'serve' ? (process.env.PORT ?? process.env.ONE_PORT) : undefined)
  const port = configuredPort === undefined ? undefined : Number(configuredPort)
  if (
    configuredPort !== undefined &&
    (!/^\d+$/.test(configuredPort) || Number(configuredPort) > 65535)
  )
    throw new Error('--port must be an integer from 0 to 65535')
  if (command === 'serve') {
    const { serveProduction } = await import('./productionServe')
    const { url } = await serveProduction(
      resolve(values.outdir ?? 'dist'),
      port ?? defaultPort,
      process.env.HOST ?? '0.0.0.0',
    )
    printServerUrl(url)
    return
  }

  const { createWebDevServer } = await import('./web')
  const { loadOneOptions, loadProjectRoutes } =
    await import('@one/bundler/project-options')
  const platform = !devTarget || devTarget === 'ios-simulator' ? 'ios' : devTarget
  process.env.NODE_ENV = 'development'
  if (devTarget) process.env.ONE_PLATFORM = platform
  const oneOptions = await loadOneOptions(root)
  async function loadNative() {
    const tools = releaseRoot ? await import('./nativeRelease') : undefined
    const reactNative = oneOptions.native !== false && oneOptions.native.reactNative
    const installed =
      tools && releaseRoot
        ? await tools.nativeDevPackages(
            root,
            releaseRoot,
            // an Android device's ABI picks its runtime once it is attached
            androidDev ? undefined : devTarget,
            reactNative,
          )
        : undefined
    const compiler: typeof import('peach-engine/core-abi/apple/dev') = await import(
      installed ? pathToFileURL(installed.entry).href : sourceDevCompiler.href
    )
    const dependencyRoot = installed?.dependencyRoot
    if (!tools || !releaseRoot || !devTarget || !installed)
      return { ...compiler, dependencyRoot, host: undefined }
    const buildTarget = async (target: NativeDevTarget, output: string, url: URL) => {
      const packages =
        installed.runtime && target === devTarget
          ? installed
          : await tools.nativeDevPackages(root, releaseRoot, target, reactNative)
      if (!packages.runtime) throw new Error(`No One runtime for ${target}`)
      return tools.runNativeDevBuild(
        root,
        target,
        packages.entry,
        packages.runtime,
        output,
        url,
      )
    }
    const host = {
      macFacades:
        devTarget === 'macos' && installed.runtime
          ? compiler.installedAppleDevHost(root, devTarget, installed.runtime).macFacades
          : undefined,
      windowsRuntime: devTarget === 'windows' ? installed.runtime : undefined,
      build:
        devTarget === 'windows'
          ? undefined
          : (output: string, url: URL) => buildTarget(devTarget, output, url),
      buildTarget,
    }
    return { ...compiler, dependencyRoot, host }
  }
  const targetPackages = devTarget ? await loadNative() : undefined
  let rebuildNativeHost: (() => Promise<void>) | undefined
  const canRebuildNativeHost =
    devTarget === 'android' || devTarget === 'ios' || devTarget === 'ios-simulator'
  const server = await createWebDevServer({
    root,
    cacheDir: join(root, '.one/cache/web'),
    oneOptions,
    port: port ?? oneOptions.server?.port ?? defaultPort,
    host: devTarget === 'ios' ? await targetPackages?.deviceServerHost(root) : undefined,
    native: {
      platform,
      async start(serverUrl) {
        const { createCoreDevRoutes, dependencyRoot, host } =
          targetPackages ?? (await loadNative())
        return createCoreDevRoutes({
          root,
          platform,
          dependencyRoot,
          macFacades: host?.macFacades,
          rebuildNativeHost: canRebuildNativeHost
            ? async () => {
                await rebuildNativeHost?.()
              }
            : undefined,
          bun: releaseRoot ? bunExecutable : undefined,
          cacheDir: join(root, '.one/cache', platform === 'ios' ? 'native' : platform),
          serverUrl,
        })
      },
    },
  })
  let closeWindow: (() => Promise<number>) | undefined
  const stop = async () => {
    await Promise.all([server.close(), closeWindow?.()])
    process.exit()
  }
  process.once('SIGTERM', stop)
  process.once('SIGINT', stop)
  printServerUrl(server.url)
  if (!(await loadProjectRoutes(root, oneOptions)).scan({ platform: 'web' }).paths.length)
    console.error('No routes yet. Add an index.tsx here, or run one create <directory>.')
  if (devTarget && targetPackages) {
    try {
      const { nativeTargetNames } = await import('./nativeRelease')
      const build = targetPackages.host?.build
      let appName: string
      if (devTarget === 'windows') {
        const runtime = targetPackages.host?.windowsRuntime
        if (!runtime)
          throw new Error('Windows development requires the installed framework')
        const manifest = oneOptions.native && oneOptions.native.app
        appName = (manifest && (manifest.displayName || manifest.name)) || 'One'
        const child = await targetPackages.openWindowsDevHost(
          root,
          runtime,
          appName,
          server.url,
        )
        closeWindow = async () => {
          await child.stdin.end()
          return child.exited
        }
        void child.exited.then((code) => {
          if (code !== 0) console.error(`The Windows app exited with code ${code}`)
          closeWindow = undefined
        })
      } else if (devTarget === 'android') {
        const buildTarget = targetPackages.host?.buildTarget
        if (!buildTarget)
          throw new Error('Android development requires the installed framework')
        const open = () =>
          targetPackages.openAndroidDevHost({
            build: buildTarget,
            root,
            serverUrl: server.url,
            device: values.device,
          })
        rebuildNativeHost = async () => {
          console.log('Kotlin source changed. Rebuilding the Android app…')
          await open()
        }
        appName = await open()
      } else {
        const open = () =>
          targetPackages.openAppleDevHost({
            target: devTarget,
            build,
            provisioningProfile: values['provisioning-profile'],
            root,
            serverUrl: server.url,
            device: values.device,
          })
        if (devTarget !== 'macos')
          rebuildNativeHost = async () => {
            console.log('Swift source changed. Rebuilding the iOS app…')
            await open()
          }
        appName = await open()
      }
      console.log(
        `Opened ${appName} on ${nativeTargetNames[devTarget]} · edits reload in place`,
      )
    } catch (error) {
      await server.close()
      throw error
    }
  }
}

if (import.meta.main) await runOne(process.argv.slice(2))
