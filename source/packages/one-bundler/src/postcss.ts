import { existsSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import { basename, dirname, join, resolve } from '@one/host-paths/path'
import {
  systemColorLightDark,
  systemColorPalette,
} from '../../one-v3/src/platform/color/systemColorPalette'
import { bunExecutable, bunEnvironment, isBunEmbedded } from './bunProcess'
import { scanStylesheet } from './cssSyntax'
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

async function runProjectPostcss(
  root: string,
  mode: BuildEnvironment['mode'],
  file: string,
  from: string,
  contents: string,
) {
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
