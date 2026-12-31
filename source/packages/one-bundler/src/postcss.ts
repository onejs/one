import { existsSync, statSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import {
  systemColorLightDark,
  systemColorPalette,
} from '../../one-v3/src/platform/color/systemColorPalette'
import { bunExecutable, bunEnvironment, isBunEmbedded } from './bunProcess'
import { scanStylesheet } from './cssSyntax'
import { basename, dirname, join, resolve } from './hostPaths'
import { resolvePath } from './resolvePath'
import type { BuildEnvironment, CompilerPlugin } from './types'

type PostcssPlugin = unknown
type PostcssProcessOptions = Record<string, unknown> & { from?: string; map?: boolean }
type PostcssRunner = (plugins: PostcssPlugin[]) => {
  process(
    css: string,
    options: PostcssProcessOptions,
  ): Promise<{
    css: string
    messages: Array<{ type?: string; file?: string; dir?: string }>
  }>
}

const systemColors = new Map(
  Object.values(
    systemColorPalette((keyword, light, dark): [string, string] => [
      keyword,
      systemColorLightDark(light, dark),
    ]),
  ),
)
const systemColorSyntax = /-apple-system-|\\/i

const configNames = [
  '.postcssrc',
  '.postcssrc.json',
  '.postcssrc.yaml',
  '.postcssrc.yml',
  ...['ts', 'cts', 'mts', 'js', 'cjs', 'mjs'].map((ext) => '.postcssrc.' + ext),
  ...['ts', 'cts', 'mts', 'js', 'cjs', 'mjs'].map((ext) => 'postcss.config.' + ext),
]

function isObject(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

async function findConfig(root: string) {
  for (let dir = root; ; dir = dirname(dir)) {
    const manifest = join(dir, 'package.json')
    if (existsSync(manifest)) {
      const data: unknown = await Bun.file(manifest).json()
      if (isObject(data) && Object.hasOwn(data, 'postcss')) return manifest
    }
    for (const name of configNames) {
      const file = join(dir, name)
      if (existsSync(file)) return file
    }
    if (dir === dirname(dir)) return
  }
}

async function processProjectPostcss(
  root: string,
  mode: BuildEnvironment['mode'],
  file: string,
  from: string,
  contents: string,
) {
  const name = basename(file)
  const source = Bun.file(file)
  const value: unknown =
    name === 'package.json'
      ? (await source.json()).postcss
      : name.endsWith('.json')
        ? await source.json()
        : /(?:rc|\.ya?ml)$/.test(name)
          ? Bun.YAML.parse(await source.text())
          : (await import(file)).default
  const context = { cwd: root, env: mode }
  const options: unknown = typeof value === 'function' ? value(context) : value
  if (!isObject(options)) throw new Error(`Invalid PostCSS config: ${file}`)
  const fromConfig = async (name: string) =>
    (await import(resolvePath(name, dirname(file)))).default
  const { plugins: pluginConfig = [], ...settings } = options
  if (!Array.isArray(pluginConfig) && !isObject(pluginConfig))
    throw new Error(`Invalid PostCSS plugins: ${file}`)
  const plugins: PostcssPlugin[] = Array.isArray(pluginConfig)
    ? pluginConfig.filter(Boolean)
    : await Promise.all(
        Object.entries(pluginConfig)
          .filter(([, options]) => options !== false)
          .map(async ([name, options]) => {
            const plugin = await fromConfig(name)
            return isObject(options) && Object.keys(options).length
              ? plugin(options)
              : plugin
          }),
      )
  for (const key of ['parser', 'syntax', 'stringifier']) {
    if (typeof settings[key] === 'string') settings[key] = await fromConfig(settings[key])
  }
  const { default: postcss }: { default: PostcssRunner } = await import(
    resolvePath('postcss', root)
  )
  const processOptions: PostcssProcessOptions = { ...settings, from, map: false }
  const result = await postcss(plugins).process(contents, processOptions)
  const watchFiles = [file]
  const watchDirectories: string[] = []
  for (const message of result.messages) {
    if (message.type === 'dependency' && typeof message.file === 'string')
      watchFiles.push(resolve(root, message.file))
    if (message.type === 'dir-dependency' && typeof message.dir === 'string')
      watchDirectories.push(resolve(root, message.dir))
  }
  return { contents: result.css, watchFiles, watchDirectories }
}

type ProjectResult = Awaited<ReturnType<typeof processProjectPostcss>>
type DevRequest = { file: string; from: string; contents: string }
type DevReply = { result?: ProjectResult; error?: string }
type DevWorker = { child: Bun.Subprocess; answer?: (reply?: DevReply) => void }

const devWorkers = new Map<string, DevWorker>()

function startDevWorker(root: string) {
  const embedded = isBunEmbedded(Bun.main)
  const entry = embedded ? 'one:postcss' : fileURLToPath(import.meta.url)
  const child = Bun.spawn([bunExecutable, entry, root], {
    cwd: root,
    env: embedded ? process.env : bunEnvironment(),
    stdin: 'ignore',
    stdout: 'inherit',
    stderr: 'ignore',
    ipc(reply: DevReply) {
      settle(reply)
      // a module that changed or threw stays loaded: the next ask gets a new process
      if (!reply.result) child.disconnect()
    },
    onExit: () => settle(),
    windowsHide: true,
  })
  const worker: DevWorker = { child }
  function settle(reply?: DevReply) {
    if (!reply?.result && devWorkers.get(root) === worker) devWorkers.delete(root)
    // an idle worker keeps no server running
    child.unref()
    worker.answer?.(reply)
    worker.answer = undefined
  }
  devWorkers.set(root, worker)
  return worker
}

// perf: a plugin such as Tailwind's remembers what it read while its process runs, so one
// stays for each app: a save shows in 60 ms instead of 208 ms with 1,500 components. it takes one stylesheet at a time, and what it does not answer
// is built in a process of its own
function askDevWorker(root: string, request: DevRequest) {
  const worker = devWorkers.get(root) ?? startDevWorker(root)
  if (worker.answer) return
  return new Promise<DevReply | undefined>((resolve) => {
    worker.answer = resolve
    worker.child.ref()
    worker.child.send(request)
  })
}

function serveDevPostcss(root: string) {
  const loaded = new Map<string, number | undefined>()
  const savedAt = (path: string) => statSync(path, { throwIfNoEntry: false })?.mtimeMs
  const hasChanged = ([path, before]: [string, number | undefined]) => {
    const now = savedAt(path)
    return now !== before || (now !== undefined && now >= performance.timeOrigin)
  }
  process.on('message', async ({ file, from, contents }: DevRequest) => {
    const reply: DevReply = {}
    try {
      if (![...loaded].some(hasChanged))
        reply.result = await processProjectPostcss(
          root,
          'development',
          file,
          from,
          contents,
        )
      for (const path of Object.keys(require.cache))
        if (!loaded.has(path)) loaded.set(path, savedAt(path))
    } catch (error) {
      reply.error = Bun.inspect(error)
    }
    process.send?.(reply)
  })
}

async function runProjectPostcss(
  root: string,
  mode: BuildEnvironment['mode'],
  file: string,
  from: string,
  contents: string,
) {
  if (mode === 'development') {
    const reply = await askDevWorker(root, { file, from, contents })
    if (reply?.error) throw new Error(reply.error)
    if (reply?.result) return reply.result
  }
  let result: ProjectResult | undefined
  const embedded = isBunEmbedded(Bun.main)
  const entry = embedded ? 'one:postcss' : fileURLToPath(import.meta.url)
  const child = Bun.spawn([bunExecutable, entry, root, mode, file, from], {
    cwd: root,
    env: embedded ? process.env : bunEnvironment(),
    stdin: new Blob([contents]),
    stdout: 'inherit',
    stderr: 'pipe',
    ipc(message: ProjectResult) {
      result = message
    },
    windowsHide: true,
  })
  const [status, errors] = await Promise.all([
    child.exited,
    new Response(child.stderr).text(),
  ])
  if (status !== 0 || !result) throw new Error(errors || `PostCSS failed for ${from}`)
  return result
}

export async function runPostcssWorker([root, mode, file, from]: string[]) {
  if (root && !mode) return serveDevPostcss(root)
  if (!root || !file || !from || (mode !== 'development' && mode !== 'production'))
    throw new Error('PostCSS needs the app, build mode, config and stylesheet paths')
  process.send?.(
    await processProjectPostcss(root, mode, file, from, await Bun.stdin.text()),
  )
}

if (import.meta.main) await runPostcssWorker(process.argv.slice(2))

function replaceSystemColors(contents: string) {
  const [declarations] = scanStylesheet(contents)
  const bytes = Buffer.from(contents)
  let rewritten = ''
  let cursor = 0
  for (const [, , , , identifiers] of declarations) {
    for (const [start, end, name] of identifiers) {
      const value = systemColors.get(name.toLowerCase())
      if (value === undefined) continue
      rewritten += bytes.toString('utf8', cursor, start) + value
      cursor = end
    }
  }
  return cursor ? rewritten + bytes.toString('utf8', cursor) : contents
}

export function postcssPlugin(
  root: string,
  mode: BuildEnvironment['mode'],
  webSystemColors = true,
): CompilerPlugin {
  let config: ReturnType<typeof findConfig> | undefined

  return {
    name: 'one:postcss',
    transform: {
      filter: /\.css$/,
      async run(module, id, _environment, kind) {
        if (
          kind !== 'file' ||
          module.loader !== 'css' ||
          typeof module.contents !== 'string'
        )
          return
        const file = await (config ??= findConfig(root))
        const result = file
          ? await runProjectPostcss(root, mode, file, id, module.contents)
          : undefined
        let contents = result?.contents ?? module.contents
        if (webSystemColors && systemColorSyntax.test(contents))
          contents = replaceSystemColors(contents)
        if (!result && contents === module.contents) return
        return {
          ...module,
          contents,
          watchFiles: [...(module.watchFiles ?? []), ...(result?.watchFiles ?? [])],
          watchDirectories: [
            ...(module.watchDirectories ?? []),
            ...(result?.watchDirectories ?? []),
          ],
        }
      },
    },
  }
}
