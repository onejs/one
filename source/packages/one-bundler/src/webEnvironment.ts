import { importMetaEnvironment } from './importMetaEnvironment'
import { oneStyleCompiler } from './oneStyleCompiler'
import { readEnvironmentFiles } from './projectEnvironment'
import { appEnvironment, type OneProjectOptions } from './projectOptions'
import { reactCompiler } from './reactCompiler'
import { typegpu } from './typegpu'

export function publicEnvironment(
  root: string,
  mode: string,
  files = readEnvironmentFiles(root, mode),
) {
  const values = { ...files, ...process.env }
  const exposed: Record<string, string> = {}
  for (const [key, value] of Object.entries(values)) {
    if (value !== undefined && /^(?:ONE_PUBLIC_|EXPO_PUBLIC_|VITE_)/.test(key))
      exposed[key] = value
  }
  for (const [key, value] of Object.entries(exposed)) {
    if (key.startsWith('ONE_PUBLIC_')) exposed[key.replace(/^ONE_/, 'EXPO_')] ??= value
  }
  return exposed
}

export function webEnvironment(options: {
  root: string
  oneOptions: OneProjectOptions
  environment?: Record<string, string>
  target: 'client' | 'ssr'
  mode: 'development' | 'production'
  serverUrl?: string
  basePath?: string
  styleName?: (name: string) => string | undefined
}) {
  const { web } = options.oneOptions
  const serverUrl =
    options.mode === 'development' && (process.env.ONE_SERVER_URL || options.serverUrl)
  const framework = {
    ONE_PLATFORM: 'web',
    ONE_REACT_RUNTIME: process.env.ONE_REACT_RUNTIME ?? 'one',
    ...(options.oneOptions.style && {
      ONE_STYLE_MEDIA: JSON.stringify(options.oneOptions.style.media),
    }),
    VITE_ENVIRONMENT: options.target,
    VITE_NATIVE: '',
    ONE_BASE_PATH: options.basePath ?? '',
    ONE_DEFAULT_RENDER_MODE:
      process.env.ONE_DEFAULT_RENDER_MODE ?? web?.defaultRenderMode ?? 'ssg',
    ...(process.env.ONE_DEBUG_ROUTER && {
      ONE_DEBUG_ROUTER: process.env.ONE_DEBUG_ROUTER,
    }),
    ...appEnvironment(options.oneOptions.app),
    ...(serverUrl && { ONE_SERVER_URL: serverUrl }),
    ...(web?.linkPrefetch !== undefined && {
      ONE_LINK_PREFETCH: String(web.linkPrefetch),
    }),
    ...(web?.hydrate !== undefined && { ONE_HYDRATE: web.hydrate }),
    ...(web?.skewProtection !== undefined && {
      ONE_SKEW_PROTECTION: String(web.skewProtection),
    }),
  }
  const files = options.oneOptions.skipEnv
    ? {}
    : readEnvironmentFiles(options.root, options.mode)
  const publicValues = publicEnvironment(options.root, options.mode, files)
  const values = { ...publicValues, ...options.environment, ...framework }
  const processValues = {
    ...(options.target === 'client' ? values : { ...publicValues, ...framework }),
    NODE_ENV: options.mode,
  }
  const serverValues: Record<string, string | undefined> = {
    ...framework,
    ...publicValues,
  }
  const compiler = reactCompiler(options.root, options.oneOptions, 'web')
  const oneStyles = oneStyleCompiler(
    'web',
    options.oneOptions.style?.media,
    options.styleName,
  )
  return {
    files,
    oneStyles,
    plugins: [
      importMetaEnvironment(
        values,
        options.target === 'client'
          ? // the define below would put every public value where this name is read
            (name) => (Object.hasOwn(processValues, name) ? undefined : '(void 0)')
          : options.mode === 'development'
            ? (name) => JSON.stringify(serverValues[name])
            : undefined,
      ),
      oneStyles.plugin,
      ...(options.oneOptions.typegpu ? [typegpu(options.root)] : []),
      compiler,
    ],
    define: {
      ...(options.target === 'client' && {
        global: 'globalThis',
        'process.env': JSON.stringify({ ...values, NODE_ENV: options.mode }),
      }),
      ...Object.fromEntries(
        Object.entries(processValues).map(([key, value]) => [
          `process.env.${key}`,
          JSON.stringify(value),
        ]),
      ),
    },
  }
}
