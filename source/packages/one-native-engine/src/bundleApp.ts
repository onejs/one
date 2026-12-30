import { realpathSync } from 'node:fs'
import { readFile, writeFile } from 'node:fs/promises'
import { discoverAndroidModules } from '@one/bundler/android-modules'
import { createDOMBundle } from '@one/bundler/dom-bundle'
import { frameworkFile } from '@one/bundler/framework-files'
import { dirname, join, modulePath, resolve } from '@one/bundler/host-paths'
import { modulePathBuilder } from '@one/bundler/module-path-builder'
import { swiftPackageDirOf } from '@one/bundler/swift-package-id'
import {
  buildNativeBundle,
  buildNativeModuleSource,
  createNativeDevEngine,
} from '@one/native-engine'
import {
  bindIOSModuleUpdates,
  moduleContractHash,
  type IOSModuleUpdateBindings,
} from '../../one-v3/src/updates/iosModuleUpdates'
import { writeNativeAotGraph } from './aot'
import { normalizeNativeAotCycles } from './aotCycles'
import { nativeAppInput, oneRuntimeInput } from './appInput'
import { pruneMacPlatformCatalog } from './macPlatformCatalog'
import { coreNativeCompiler } from './nativeCompiler'
import {
  pruneUnselectedMacSdkEntries,
  pruneUnusedSdkFacadeGlobals,
} from './sdkFacadeGlobals'
import { discoverOneSdkSelectionWithDiagnostics } from './sdkSelection'
import {
  discoverNitroPackages,
  discoverReactNativeLibraries,
  isNitroPackageFile,
  androidLinkSet,
  discoverOneLinkSet,
  discoverOneSdkFrameworks,
  discoverOneServices,
  oneDrawingInput,
  importsNativePackage,
} from './serviceGraph'
import type { CompilerPlugin } from '@one/bundler'
import type { LoadedOneProjectOptions } from '@one/bundler/project-options'
import type { NativeEngineOptions } from '@one/native-engine'
import type { NativeAotGraph, NativeAotModule } from '@one/native-engine/types'

function coreAppBundleOptions({
  root,
  entry,
  bun,
  output,
  production,
  platform,
  routerRoot,
  oneOptions,
  dependencyRoot,
  dom,
  host,
  plugins = [],
  assetUrl,
  nativeAssets,
  linkedSwiftRoutes,
  leadingPlugins = [],
}: {
  root: string
  entry: string
  bun: string
  output: string
  production: boolean
  platform: 'ios' | 'macos' | 'android' | 'linux' | 'windows'
  routerRoot?: string
  oneOptions?: LoadedOneProjectOptions
  dependencyRoot?: string
  dom?: CompilerPlugin
  host?: CompilerPlugin
  plugins?: CompilerPlugin[]
  assetUrl?: NativeEngineOptions['assetUrl']
  nativeAssets?: Map<string, Uint8Array>
  linkedSwiftRoutes?: boolean
  // resolve ahead of the core host rules
  leadingPlugins?: CompilerPlugin[]
}): NativeEngineOptions {
  const compiler = coreNativeCompiler({
    root,
    platform,
    mode: production ? 'production' : 'development',
    routerRoot,
    oneOptions,
    dependencyRoot,
    nativeAssets,
    linkedSwiftRoutes,
  })
  return {
    root,
    entry: resolve(entry),
    platform,
    bun,
    // typescript skips a folder named with a dot, so a project's check never reads generated sources
    cacheDir: join(output, '.bundle-cache'),
    assetUrl,
    dependencyRoot,
    ...compiler,
    plugins: [
      ...leadingPlugins,
      ...(dom ? [dom] : []),
      ...(host ? [host] : []),
      ...(compiler.plugins ?? []),
      ...plugins,
    ],
  }
}

type CoreAppBundleInput = Omit<
  Parameters<typeof coreAppBundleOptions>[0],
  'production' | 'dom' | 'nativeAssets'
>

const reactNativePackage =
  /(?:^|\/)node_modules\/(?:@react-native(?:-[^/]+)?\/|(?:@[^/]+\/)?react-native(?:[-/]|$))/
const reactNativeAdapters = [
  frameworkFile('packages/peach-engine/core-abi/react-native') + '/',
  frameworkFile('packages/peach-engine/src/react-native') + '/',
]
const platformHostPreludes = {
  ios: frameworkFile('packages/peach-engine/core-abi/ios/globals.ts'),
  macos: frameworkFile('packages/peach-engine/core-abi/macos/globals.ts'),
  android: frameworkFile('packages/peach-engine/core-abi/android/globals.ts'),
} as const
const reactNativeRegistry = frameworkFile(
  'packages/peach-engine/core-abi/react-native/native-registry.ts',
)

export function reachableAppModules<
  Module extends Pick<NativeAotModule, 'id' | 'dependencies'>,
>(modules: readonly Module[], appEntry: string): Module[] {
  const entry = modulePath(realpathSync(appEntry))
  const byId = new Map(modules.map((module) => [module.id, module]))
  const reachable = new Set([entry])
  const appDependencies: Module[] = []
  for (const id of reachable) {
    const module = byId.get(id)
    if (!module) continue
    appDependencies.push(module)
    for (const dependency of Object.values(module.dependencies)) reachable.add(dependency)
  }
  return appDependencies
}

function verifyNativeModules(
  options: LoadedOneProjectOptions | undefined,
  modules: readonly Pick<NativeAotModule, 'id' | 'dependencies'>[],
  appEntry?: string,
) {
  if (!options?.native || options.native.reactNative) return
  const appModules = appEntry ? reachableAppModules(modules, appEntry) : modules
  if (appEntry && appModules.length === 0)
    throw new Error(`native app entry was not bundled: ${appEntry}`)
  const byId = new Map(appModules.map((module) => [module.id, module]))
  const importers = new Map<string, string[]>()
  for (const { id, dependencies } of appModules)
    for (const dependency of Object.values(dependencies))
      importers.set(dependency, [...(importers.get(dependency) ?? []), id])
  // Nitro packages reach react-native through the compatibility host; nothing else
  // in a plain app may
  const reached = new Set(
    appEntry
      ? [modulePath(realpathSync(appEntry))]
      : appModules.flatMap(({ id }) => (importers.has(id) ? [] : [id])),
  )
  for (const id of reached) {
    if (isNitroPackageFile(id)) continue
    for (const dependency of Object.values(byId.get(id)?.dependencies ?? {}))
      reached.add(dependency)
  }
  for (const id of reached) {
    if (
      !isNitroPackageFile(id) &&
      (reactNativeAdapters.some((prefix) => id.startsWith(prefix)) ||
        reactNativePackage.test(id))
    ) {
      const from = (importers.get(id) ?? []).filter((importer) => reached.has(importer))
      throw new Error(
        `native.reactNative is false but the app bundles a React Native module: ${id}${from.length ? `, imported by ${from.join(', ')}` : ''}`,
      )
    }
  }
}

export async function buildCoreAppRelease(
  input: CoreAppBundleInput & { appEntry?: string },
  nativeAssets?: Map<string, Uint8Array>,
) {
  const { root, platform, routerRoot, oneOptions } = input
  const dom =
    routerRoot !== undefined && oneOptions
      ? createDOMBundle(root, oneOptions, 'production')
      : undefined
  const release = await buildNativeBundle(
    coreAppBundleOptions({
      ...input,
      production: true,
      dom: dom?.native,
      nativeAssets,
    }),
  )
  verifyNativeModules(oneOptions, release.aot.modules, input.appEntry)
  return release
}

// desktop hosts import app.js as a module, which preserves top-level await in lazy routes.
export async function bundleReleaseAot(
  aot: NativeAotGraph,
  format: 'iife' | 'esm' = 'iife',
): Promise<string> {
  const oneSource = frameworkFile('packages/one-v3/src') + '/'
  const byId = new Map(aot.modules.map((module) => [module.id, module]))
  const result = await Bun.build({
    entrypoints: [aot.entry],
    target: 'browser',
    format,
    minify: true,
    define: aot.define,
    plugins: [
      {
        name: 'one-release-aot',
        setup(host) {
          const build = modulePathBuilder(host)
          build.onResolve({ filter: /.*/ }, (args) => {
            if (!args.importer) return { path: aot.entry, namespace: 'aot' }
            const deps = byId.get(args.importer)?.dependencies
            const target = deps?.[args.path] ?? deps?.['\0require:' + args.path]
            if (!target) {
              // dead conditional requires (e.g. stock reconciler under ONE_REACT_RUNTIME=one)
              // are pruned from the AOT dependency map; stub them so Bun dead-code eliminates them
              if (args.kind === 'require-call') {
                return { path: args.path, namespace: 'aot-dead' }
              }
              throw new Error(
                `Unresolved release import ${JSON.stringify(args.path)} from ${args.importer}`,
              )
            }
            // bun reads no package.json for these modules, so repeat what one's says:
            // its source modules are free to drop when nothing reads them
            return {
              path: target,
              namespace: 'aot',
              sideEffects: !(target.startsWith(oneSource) && /\.[jt]sx?$/.test(target)),
            }
          })
          build.onLoad({ filter: /.*/, namespace: 'aot-dead' }, (args) => ({
            contents: `throw new Error(${JSON.stringify('Unresolved optional require: ' + args.path)});`,
            loader: 'js',
          }))
          build.onLoad({ filter: /.*/, namespace: 'aot' }, (args) => {
            const mod = byId.get(args.path)
            if (!mod) throw new Error(`Missing release module: ${args.path}`)
            // the graph resolved jsx through the project's tsconfig, which Bun does not
            // read for these modules, so each names its own import source
            const jsx = Object.keys(mod.dependencies).find(
              (id) => id.endsWith('/jsx-runtime') && !id.startsWith('\0'),
            )
            const contents =
              jsx &&
              jsx !== 'react/jsx-runtime' &&
              !mod.contents.includes('@jsxImportSource')
                ? `/** @jsxImportSource ${jsx.slice(0, -'/jsx-runtime'.length)} */ ${mod.contents}`
                : mod.contents
            return { contents, loader: mod.loader }
          })
        },
      },
    ],
  })
  if (!result.success) {
    throw new AggregateError(result.logs, 'One release bundle failed')
  }
  const output = result.outputs[0]
  if (!output) throw new Error('One release bundle emitted no output')
  return output.text()
}

export function createCoreAppDevEngine(
  input: CoreAppBundleInput &
    Pick<
      NativeEngineOptions,
      'serverUrl' | 'hotPath' | 'deferredRouteUrl' | 'onUpdate' | 'define'
    >,
) {
  const { root, platform, routerRoot, oneOptions } = input
  const dom =
    routerRoot !== undefined && oneOptions
      ? createDOMBundle(root, oneOptions, 'development')
      : undefined
  const options = coreAppBundleOptions({
    ...input,
    production: false,
    dom: dom?.native,
  })
  return createNativeDevEngine({
    ...options,
    define: { ...options.define, ...input.define },
    serverUrl: input.serverUrl,
    hotPath: input.hotPath,
    deferredRouteUrl: input.deferredRouteUrl,
    onUpdate: input.onUpdate,
  })
}

export function buildCoreModuleSource(
  input: CoreAppBundleInput,
  embeddedModule: (id: string) => string | undefined,
) {
  return buildNativeModuleSource(
    coreAppBundleOptions({ ...input, production: true }),
    embeddedModule,
  )
}

export async function bundleCoreApp({
  compiled,
  bundleNativeAssets,
  moduleUpdates,
  installedServices,
  hostPrelude,
  ...input
}: CoreAppBundleInput & {
  compiled: boolean
  bundleNativeAssets?: boolean
  moduleUpdates?: IOSModuleUpdateBindings
  installedServices?: readonly string[]
  hostPrelude?: string
}) {
  const { root, output, platform } = input
  let inputs: string[]
  let graph: NativeAotGraph | undefined
  let workers: ReadonlyMap<string, string> | undefined
  let moduleContract: string | undefined
  const nativeAssets =
    compiled && (bundleNativeAssets ?? (platform === 'android' || platform === 'macos'))
      ? new Map<string, Uint8Array>()
      : undefined
  if (compiled) {
    const release = await buildCoreAppRelease(input, nativeAssets)
    graph = release.aot
    if (platform === 'ios' && !moduleUpdates) pruneUnusedSdkFacadeGlobals(graph.modules)
    const macCatalog = input.oneOptions?.alias?.macos?.one
    if (platform === 'macos' && macCatalog && !moduleUpdates)
      pruneMacPlatformCatalog(graph, macCatalog)
    workers = release.workerEntries
    if (moduleUpdates) {
      const contract = JSON.stringify(bindIOSModuleUpdates(graph, root, moduleUpdates))
      await writeFile(join(output, 'one-module-update-contract.json'), contract)
      moduleContract = moduleContractHash(contract)
    }
    inputs = graph.modules.map((module) => module.id)
  } else {
    const engine = await createCoreAppDevEngine(input)
    try {
      inputs = await engine.moduleIds()
      verifyNativeModules(
        input.oneOptions,
        inputs.map((id) => ({ id, dependencies: {} })),
      )
    } finally {
      await engine.close()
    }
  }
  const oneSdkFrameworks = discoverOneSdkFrameworks(inputs)
  const sdkUsage =
    graph && (platform === 'ios' || platform === 'macos') && !moduleUpdates
      ? discoverOneSdkSelectionWithDiagnostics(graph.modules)
      : undefined
  const oneSdkSelection = sdkUsage?.selection
  if (graph && platform === 'macos' && oneSdkSelection && sdkUsage)
    pruneUnselectedMacSdkEntries(
      graph.modules,
      oneSdkSelection.entries,
      oneSdkSelection.protocols,
      sdkUsage.diagnostics.usedExports,
      sdkUsage.diagnostics.usedInstanceMembers.includes('constructor'),
    )
  const nativeOptions = input.oneOptions?.native
  const needsWeb = !nativeOptions
  const oneLinkSet =
    graph && (platform === 'ios' || platform === 'macos' || platform === 'android')
      ? discoverOneLinkSet(
          root,
          graph.modules,
          oneSdkFrameworks,
          needsWeb,
          platform === 'android' ? androidLinkSet : undefined,
        )
      : undefined
  let aot: { graph: NativeAotGraph; entry: string; workerEntries: string[] } | undefined
  if (graph) {
    normalizeNativeAotCycles(graph.modules)
    const globals =
      hostPrelude ??
      (platform === 'ios' || platform === 'macos'
        ? nativeAppInput(platformHostPreludes[platform])
        : platform === 'android' && workers?.size
          ? nativeAppInput(platformHostPreludes.android)
          : undefined)
    const entry = await writeNativeAotGraph(
      graph,
      join(output, 'aot'),
      globals
        ? {
            id: globals,
            sourcePath: globals,
            contents: await readFile(globals, 'utf8'),
            loader: globals.endsWith('.js') ? 'js' : 'ts',
            dependencies: {},
          }
        : undefined,
      nativeOptions && nativeOptions.reactNative,
    )
    const workerEntries = await Promise.all(
      Array.from(workers ?? [], async ([name, contents]) => {
        const file = join(dirname(entry), name)
        await writeFile(file, contents)
        return file
      }),
    )
    aot = { graph, entry, workerEntries }
  }
  return {
    aot,
    moduleContract,
    nativeAssets,
    nativeModules: inputs.includes(nativeAppInput(reactNativeRegistry)),
    // the catalog is the Apple Nitro registry
    oneServices:
      platform === 'android'
        ? []
        : discoverOneServices(
            root,
            inputs,
            installedServices,
            oneLinkSet !== undefined && !!nativeOptions,
          ),
    oneSdkFrameworks,
    oneSdkSelection,
    oneLinkSet,
    androidModules:
      platform === 'android' ? discoverAndroidModules(root, inputs) : undefined,
    nitroPackages:
      nativeOptions &&
      nativeOptions.reactNative === false &&
      (platform === 'ios' || platform === 'macos' || platform === 'android')
        ? discoverNitroPackages(inputs, platform === 'android' ? 'android' : 'apple')
        : [],
    reactNativeLibraries:
      nativeOptions &&
      nativeOptions.reactNative &&
      (platform === 'ios' || platform === 'android')
        ? discoverReactNativeLibraries(
            inputs,
            platform === 'android' ? 'android' : 'apple',
          )
        : [],
    swiftPackages:
      platform === 'macos' || platform === 'ios'
        ? Array.from(
            new Set(
              inputs
                .filter((path) => path.endsWith('.swift'))
                .map(swiftPackageDirOf)
                .filter((dir) => dir !== undefined),
            ),
          )
        : [],
    nitroImage: importsNativePackage(root, inputs, 'react-native-nitro-image'),
    nitroWebImage: importsNativePackage(root, inputs, 'react-native-nitro-web-image'),
    posthogPackages: [
      {
        name: '@posthog/react-native-plugin',
        module: 'PosthogReactNativePlugin',
      },
      {
        name: 'posthog-react-native-session-replay',
        module: 'PosthogReactNativeSessionReplay',
      },
    ].filter(({ name }) => importsNativePackage(root, inputs, name)),
    guestPreview: importsNativePackage(root, inputs, 'peach-preview'),
    nativeSQLite: importsNativePackage(root, inputs, '@op-engineering/op-sqlite'),
    markdown:
      inputs.includes(oneRuntimeInput('ios/native-markdown.tsx')) ||
      importsNativePackage(root, inputs, 'react-native-enriched-markdown'),
    drawing: oneLinkSet?.drawing ?? inputs.includes(oneDrawingInput),
    simulators: inputs.includes(oneRuntimeInput('macos/simulators.ts')),
    web: oneLinkSet
      ? oneLinkSet.groups.includes('web')
      : needsWeb || inputs.includes(oneRuntimeInput('ios/webview-host.ts')),
  }
}
