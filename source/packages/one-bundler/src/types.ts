import type { SourceEdits } from './sourceEdits'
import type { SourceSyntax } from './sourceSyntax'
import type { WebBootstrapPreloads } from './webServerContract'

export const virtualNamespace = 'one-virtual'

export interface BuildEnvironment {
  name: string
  consumer: 'client' | 'server'
  mode: 'development' | 'production'
  platform: 'web' | 'ios' | 'android' | 'macos' | 'linux' | 'windows'
}

export type ModuleLoader = 'js' | 'jsx' | 'ts' | 'tsx' | 'json' | 'css' | 'file' | 'wasm'
export type ImportKind = 'import' | 'require' | 'dynamic-import' | 'other' | 'unknown'
export type ModuleKind = 'file' | 'virtual'

export interface WebClientAssets {
  entry: string
  bootstrapPreloads?: WebBootstrapPreloads
  staticPreloads?: ReadonlyMap<string, readonly string[]>
  entryPreloads?: readonly string[]
  routePreloads?: Record<string, string[]>
  routeCss?: Record<string, string[]>
  routeDocumentCss?: Record<string, string>
  css?: readonly string[]
  cssContentsByPath?: Record<string, string>
  styleNames?: ReadonlyMap<string, string>
}

export type ResolvedModule =
  | { kind: 'file'; path: string; external?: boolean }
  | { kind: 'virtual'; id: string }

export interface LoadedModule {
  contents: string | Uint8Array
  loader: ModuleLoader
  // maps the current contents back to the original source across all transforms
  map?: string
  // absolute paths whose changes invalidate this module
  watchFiles?: readonly string[]
  // absolute directories whose entries invalidate this module
  watchDirectories?: readonly string[]
}

export interface CompilerPlugin {
  name: string
  namespaces?: readonly string[]
  // virtual importers use `${virtualNamespace}:${id}`
  resolve?: (
    specifier: string,
    importer: string,
    environment: BuildEnvironment,
    kind: ImportKind,
  ) => ResolvedModule | undefined
  load?: {
    filter: RegExp
    // asked again for a file that no filter, no loader and no plugin took
    otherFiles?: true
    run: (
      id: string,
      environment: BuildEnvironment,
      kind: ModuleKind,
    ) => LoadedModule | undefined | Promise<LoadedModule | undefined>
  }
  syntax?: {
    filter: RegExp
    run(
      source: string,
      file: string,
      environment: BuildEnvironment,
      kind: ModuleKind,
      syntax: () => SourceSyntax,
      edits: () => SourceEdits,
    ): void
  }
  transform?: {
    filter: RegExp
    run: (
      module: LoadedModule,
      id: string,
      environment: BuildEnvironment,
      kind: ModuleKind,
    ) => LoadedModule | undefined | Promise<LoadedModule | undefined>
  }
}
