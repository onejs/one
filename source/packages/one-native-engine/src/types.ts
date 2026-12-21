import type { BuildEnvironment } from '@one/bundler'

export type NativePlatform = Exclude<BuildEnvironment['platform'], 'web'>

export interface Revision {
  epoch: string
  sequence: number
}

export interface NativeModule {
  exports: unknown
}

export type ModuleFactory = (
  module: NativeModule,
  exports: unknown,
  require: (specifier: string) => unknown,
  $RefreshReg$: ((type: unknown, id: string) => void) | undefined,
  $RefreshSig$: RefreshRuntime['createSignatureFunctionForTransform'] | undefined,
  __filename: string,
  __dirname: string,
  __import: (specifier: string) => Promise<unknown>,
  __isCommonJS: (specifier: string) => boolean,
) => void | Promise<void>

export interface ModuleDefinition {
  id: string
  format: 'esm' | 'cjs'
  dependencies: Record<string, string>
  ordinal?: number
  factory: ModuleFactory
}

export interface RefreshRuntime {
  injectIntoGlobalHook: (target: typeof globalThis) => void
  register: (type: unknown, id: string) => void
  getFamilyByType: (type: unknown) => RefreshFamily | undefined
  isLikelyComponentType: (type: unknown) => boolean
  createSignatureFunctionForTransform: () => (...args: unknown[]) => unknown
  performReactRefresh: () => RefreshUpdate | null
}

export type RefreshFamily = { current: unknown }

export type RefreshUpdate = {
  updatedFamilies: ReadonlySet<RefreshFamily>
  staleFamilies: ReadonlySet<RefreshFamily>
}

export type UpdateResult = { type: 'refresh' } | { type: 'reload'; reason: string }

export interface NativeRuntime {
  start: (revision: Revision, modules: ModuleDefinition[], entry: string) => unknown
  apply: (
    revision: Revision,
    modules: ModuleDefinition[],
    removed: string[],
  ) => UpdateResult
  register: (revision: Revision, modules: ModuleDefinition[]) => void
  refreshFamily: RefreshRuntime['getFamilyByType']
  onRefresh: (listener: (update: RefreshUpdate) => boolean) => () => void
  require: (id: string) => unknown
  revision: () => Revision
}

export interface NativeDevHost {
  bundleURL?: string
  nativeRevision?: string
  reload: () => void
  error: (message: string) => void
  // shows a development status such as a rebuild in progress; no text hides it
  status?: (text?: string) => void
  // hides the compile error once a corrected update applies in place
  clearError?: () => void
  evaluateChunk?: (code: string) => Promise<void>
  connectConsole?: (socket: WebSocket) => void
  onConnect?: (disconnect: () => void) => void
}

export type NativeConsoleLevel = 'log' | 'info' | 'warn' | 'error' | 'debug'

export interface NativeBundle {
  code: string
  map: string
  revision: Revision
  readonly workerEntries?: ReadonlyMap<string, string>
}

export interface NativeReleaseBundle extends NativeBundle {
  mode: 'production'
  aot: NativeAotGraph
}

export interface NativeAotModule {
  id: string
  sourcePath?: string
  format?: 'esm' | 'cjs'
  map?: string
  contents: string
  loader: 'js' | 'jsx' | 'ts' | 'tsx' | 'json'
  dependencies: Record<string, string>
}

export interface NativeAotGraph {
  entry: string
  modules: NativeAotModule[]
  define: Record<string, string>
}

export type NativeUpdate =
  | { type: 'update'; bundle: NativeBundle }
  | { type: 'error'; message: string }
  | { type: 'building' }

declare global {
  var __oneNative: NativeRuntime
  var __oneNativeHost: NativeDevHost
  var __oneNativeConnect: (
    url: string,
    runtime: NativeRuntime,
    host: NativeDevHost,
    platform?: 'native' | 'web',
  ) => WebSocket
}
