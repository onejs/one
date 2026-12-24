import { existsSync, statSync } from 'node:fs'
import { basename, join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { posixSeparators } from '@one/host-paths'
import { discoverProjectRoutes, type ProjectRoutes } from '@one/route-manifest/project'
import type { environmentGuard } from './environmentGuard'
import type { NativeAppIcon, NativeAppManifest } from './nativeAppManifest'
import type { SitemapOptions } from './sitemap'
import type { CompilerPlugin } from './types'
import type { BunPlugin } from './userBunPlugins'
import type { WebServerBuild } from './webServerContract'
import type { RenderMode } from '@one/route-manifest'

export type { NativeAppManifest } from './nativeAppManifest'

type Platform = 'web' | 'native'
type CompilerEnvironment =
  | 'ios'
  | 'android'
  | 'macos'
  | 'linux'
  | 'windows'
  | 'client'
  | 'ssr'
type CompilerFilter =
  | boolean
  | RegExp
  | ((id: string, env: CompilerEnvironment) => boolean)
type DeployTarget = 'node' | 'vercel' | 'cloudflare'
type Pem = string | Uint8Array
type Key =
  | Pem
  | { pem: Pem; passphrase?: string }
  | { export(options: { type: 'pkcs8'; format: 'pem' }): Pem }
type ServerOptions = {
  key?: Pem | Key[]
  cert?: Pem | Pem[]
  ca?: Pem | Pem[]
  passphrase?: string
  requestCert?: boolean
  rejectUnauthorized?: boolean
  ciphers?: string
  secureOptions?: number
}

export type WarmRouteSnapshot = {
  name: string
  params?: Record<string, unknown>
  path?: string
  state?: WarmNavigationSnapshot
}

export type WarmNavigationSnapshot = {
  index?: number
  type?: string
  routes: WarmRouteSnapshot[]
}

export type WarmStartOptions = {
  enabled?: boolean
  schemaVersion?: number
  maxAgeMs?: number
  restoreRoute?: boolean
  restoreWebRoute?: boolean
  preloadRoutes?: boolean
  includeRoutes?: string[]
  excludeRoutes?: string[]
  alignRoute?: (saved: {
    pathname: string
    state: WarmNavigationSnapshot
  }) => boolean | string | WarmNavigationSnapshot | null | undefined
}

export type WebAppFlags = {
  warmStart?: boolean | WarmStartOptions
}

export interface OneIOSShareExtension {
  appGroup: string
  displayName?: string
  sources: readonly string[]
  principalClass: string
  // also stamps the android share intent filters
  accepts: {
    text?: boolean
    webURLs?: number
    images?: number
    videos?: number
    files?: number
  }
}

export type OneIOSAppOptions = NonNullable<NativeAppManifest['ios']> & {
  diagnostics?: boolean
  shareExtension?: OneIOSShareExtension
  teamId?: string
}

export type OneAndroidAppOptions = NonNullable<NativeAppManifest['android']> & {
  languageModel?: boolean
  playBillingPublicKey?: string
}

// the native manifest prebuild and the shell generators read: the app block's
// identity resolved onto native.app's native-only settings
export type OneNativeApp = NativeAppManifest & {
  android?: OneAndroidAppOptions
  ios?: OneIOSAppOptions
}

export type OneNativeAppOptions = Omit<
  OneNativeApp,
  'name' | 'displayName' | 'scheme' | 'version' | 'icon'
>

export type AppMetaValue =
  | string
  | number
  | boolean
  | null
  | readonly AppMetaValue[]
  | { readonly [key: string]: AppMetaValue }

export interface OneAppOptions {
  // the display name on every platform
  name: string
  // the deep link scheme
  scheme?: string
  url?: string
  version?: string
  // a path is drawn on a white ground; the object form sets the ground and
  // the ios dark and tinted appearances
  icon?: string | NativeAppIcon
  // the app's own properties, read as AppInfo.meta and typed from this config
  meta?: { readonly [key: string]: AppMetaValue }
}

export interface OneAndroidModulesOptions {
  sources: readonly string[]
  dependencies?: readonly string[]
}

export interface OneProjectOptions {
  app?: OneAppOptions
  routesDirectory?: string
  alias?: Partial<
    Record<Platform | CompilerEnvironment | 'macos' | 'linux', Record<string, string>>
  >
  router?: {
    root?: string
    ignoredRouteFiles?: readonly string[]
    linking?: { scheme?: string | string[]; prefixes?: string[] }
    restore?: boolean
    experimental?: { typedRoutesGeneration?: false | 'type' | 'runtime' }
  }
  setupFile?:
    | string
    | Partial<
        Record<
          | 'client'
          | 'server'
          | 'native'
          | 'ios'
          | 'android'
          | 'macos'
          | 'linux'
          | 'windows',
          string
        >
      >
  config?: { tsConfigPaths?: boolean | { ignoreConfigErrors?: boolean } }
  style?: { media: Record<string, string> }
  typegpu?: boolean
  react?: {
    compiler?: CompilerFilter | Platform | Partial<Record<Platform, CompilerFilter>>
  }
  native?:
    | false
    | {
        key?: string
        // native-only build settings; the shared identity is the top-level app block
        app?: OneNativeAppOptions
        css?: boolean
        reactNative?: boolean
        androidModules?: OneAndroidModulesOptions
        rootWrapper?: string
        // public/ files copied into native apps: all by default, none, or those matching these globs
        public?: boolean | string[]
      }
  web?: {
    // 'dom', 'canvas', or a module exporting createApp and createServerApp
    renderer?: 'dom' | 'canvas' | (string & {})
    plugins?: { client?: readonly CompilerPlugin[]; server?: readonly CompilerPlugin[] }
    defaultRenderMode?: RenderMode
    redirects?: WebServerBuild['redirects']
    deploy?: DeployTarget | { target: DeployTarget; url?: string }
    inlineLayoutCSS?: boolean
    linkPrefetch?: false | 'hover' | 'viewport' | 'intent'
    hydrate?: 'load' | 'paint' | 'intent'
    skewProtection?: boolean | 'proactive'
    sitemap?: boolean | SitemapOptions
  }
  devtools?:
    | boolean
    | {
        inspector?: boolean
        editor?: string
        seoPreview?: boolean
        plugins?: string[]
      }
  server?: { host?: string; port?: number; https?: ServerOptions }
  ssr?: { external?: readonly string[] }
  bun?: { conditions?: string[]; plugins?: readonly BunPlugin[] }
  data?: { schema?: string; migrations?: string }
  skipEnv?: boolean
  build?: {
    concurrency?: number
    workers?: boolean
    securityScan?:
      | boolean
      | 'warn'
      | 'error'
      | { level?: 'warn' | 'error'; safePatterns?: (string | RegExp)[] }
  }
  environmentGuards?: Parameters<typeof environmentGuard>[0]
  nativeCompiler?: {
    define?: Record<string, string>
    iosNitroModules?: readonly (
      | string
      | { path: string; debug?: boolean; swiftPackage?: 'posthog-ios' }
    )[]
    plugins?: readonly CompilerPlugin[]
  }
}

export type LoadedOneProjectOptions = Omit<OneProjectOptions, 'native'> & {
  native:
    | false
    | (Omit<Exclude<OneProjectOptions['native'], false | undefined>, 'app'> & {
        app?: OneNativeApp
        css: boolean
        reactNative: boolean
        public: boolean | string[]
      })
}

// the native manifest is the app block's identity over native.app. the
// executable takes the name's letters, digits and underscores.
export function resolveNativeApp(
  app: OneAppOptions | undefined,
  native: OneNativeAppOptions | undefined,
): OneNativeApp | undefined {
  if (!app) {
    if (native) throw new Error('native.app needs the app block: set app.name')
    return
  }
  const { name, scheme, version, icon } = app
  return {
    ...native,
    name: name.replace(/[^a-z0-9_]/gi, ''),
    displayName: name,
    ...(scheme !== undefined && { scheme }),
    ...(version !== undefined && { version }),
    ...(icon !== undefined && {
      icon:
        typeof icon === 'string' ? { source: icon, backgroundColor: '#ffffff' } : icon,
    }),
  }
}

export function resolveAppleApp(root: string, app: OneNativeApp | undefined) {
  const displayName = app?.displayName ?? app?.name ?? (basename(root) || 'App')
  if (!displayName.trim() || /[/:\u0000-\u001f]/.test(displayName))
    throw new Error('app.name must be a valid file name')
  const normalized = displayName.normalize('NFKD').replace(/\p{M}/gu, '')
  const executable = normalized.replace(/[^a-z0-9_]/gi, '')
  const slug = normalized
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-|-$/g, '')
  const segment = /^[a-z]/.test(slug)
    ? slug
    : 'app-' + (slug || Bun.hash(displayName).toString(36))
  return {
    ...app,
    name: app?.name ?? (/^[a-z]/i.test(executable) ? executable : 'App' + executable),
    displayName,
    ios: { ...app?.ios, bundleId: app?.ios?.bundleId ?? 'dev.one.app.' + segment },
  } satisfies OneNativeApp
}

// the app block as the compile-time ONE_APP value AppInfo reads on every platform
export function appEnvironment(app: OneAppOptions | undefined): Record<string, string> {
  if (!app) return {}
  const { name, scheme, url, version, meta } = app
  return { ONE_APP: JSON.stringify({ name, scheme, url, version, meta }) }
}

// the web renderer module and compiler plugins: a call's renderer before the project's, and the
// project's plugins ahead of the call's
export function webRendering(
  oneOptions: OneProjectOptions,
  options: {
    renderer?: string
    clientPlugins?: readonly CompilerPlugin[]
    serverPlugins?: readonly CompilerPlugin[]
  },
) {
  const { renderer, plugins } = oneOptions.web ?? {}
  return {
    renderer:
      options.renderer ??
      (renderer === 'dom' || renderer === 'canvas' ? undefined : renderer),
    clientPlugins: [...(plugins?.client ?? []), ...(options.clientPlugins ?? [])],
    serverPlugins: [...(plugins?.server ?? []), ...(options.serverPlugins ?? [])],
  }
}

export async function loadOneOptions(root: string): Promise<LoadedOneProjectOptions> {
  const file = resolve(root, 'one.config.ts')
  const options: OneProjectOptions = existsSync(file)
    ? (await import(pathToFileURL(file).href)).default
    : {}
  if (!options || typeof options !== 'object' || Array.isArray(options))
    throw new Error(`${file} must default export One options`)
  const { app, native } = options
  if (
    app !== undefined &&
    (!app || typeof app !== 'object' || typeof app.name !== 'string' || !app.name)
  )
    throw new Error(`${file}: app.name must be the app's display name`)
  if (native === false) return { ...options, native }
  if (
    native !== undefined &&
    (!native || typeof native !== 'object' || Array.isArray(native))
  )
    throw new Error(`${file}: native must be an options object or false`)
  const { css = true, reactNative = false, public: publicFiles = true } = native ?? {}
  if (typeof css !== 'boolean' || typeof reactNative !== 'boolean')
    throw new Error(`${file}: native.css and native.reactNative must be booleans`)
  if (
    typeof publicFiles !== 'boolean' &&
    !(Array.isArray(publicFiles) && publicFiles.every((glob) => typeof glob === 'string'))
  )
    throw new Error(`${file}: native.public must be a boolean or an array of globs`)
  return {
    ...options,
    native: {
      ...native,
      app: resolveNativeApp(app, native?.app),
      css,
      reactNative,
      public: publicFiles,
    },
  }
}

export function loadProjectRoutes(
  root: string,
  options: OneProjectOptions,
  override?: string,
): Promise<ProjectRoutes> {
  return discoverProjectRoutes(
    root,
    override ?? options.routesDirectory ?? options.router?.root,
  )
}

// the public/ files a native app ships, per native.public: all, none, or those matching its globs
export function nativePublicFiles(root: string, include: boolean | readonly string[]) {
  const directory = join(root, 'public')
  if (include === false || !existsSync(directory)) return []
  const globs =
    include === true ? undefined : include.map((pattern) => new Bun.Glob(pattern))
  return [...new Bun.Glob('**/*').scanSync({ cwd: directory })]
    .map((file) => posixSeparators(file))
    .filter((file) => !globs || globs.some((glob) => glob.match(file)))
    .sort()
    .map((file) => ({
      path: '/' + file,
      file: join(directory, file),
      size: statSync(join(directory, file)).size,
    }))
}

const megabyte = 1024 * 1024
const megabytes = (size: number) => `${(size / megabyte).toFixed(1)} MB`

export function nativePublicWarning(files: readonly { path: string; size: number }[]) {
  const total = files.reduce((sum, { size }) => sum + size, 0)
  const large = files
    .filter(({ size }) => size > megabyte)
    .sort((a, b) => b.size - a.size)
  if (total <= 25 * megabyte && files.length <= 500 && !large.length) return
  const largest = large.length
    ? `; over 1 MB: ${large
        .slice(0, 5)
        .map(({ path, size }) => `${path.slice(1)} ${megabytes(size)}`)
        .join(', ')}${large.length > 5 ? `, ${large.length - 5} more` : ''}`
    : ''
  return `public/ adds ${megabytes(total)} (${files.length} files) to native apps${largest}. Set native.public to the files the app uses, or false.`
}
