import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { mkdtemp, readFile, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { extname, join, relative, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { build } from 'bun'
import { createBunPlugin } from './bun'
import { webSchemeColors } from './cssSyntax'
import { createModuleResolver } from './moduleResolver'
import { postcssPlugin } from './postcss'
import { createResourcePathResolver, resolveStylesheetResource } from './resourcePath'
import type { CompilerPlugin } from './types'

async function buildStylesheet(
  id: string,
  outdir: string,
  root: string,
  publicDir: string,
  mode: 'development' | 'production',
  platform: 'native' | 'web',
) {
  const css = createBunPlugin([postcssPlugin(root, mode, platform !== 'native')], {
    name: 'css',
    platform: 'web',
    consumer: 'client',
    mode,
  })
  const resolveResource = createResourcePathResolver(root, publicDir)
  const nativeAssets = new Map<string, { file: string; suffix: string }>()
  const result = await build({
    entrypoints: ['one-css:entry'],
    target: 'browser',
    format: 'esm',
    outdir,
    minify: platform === 'web' && mode === 'production',
    metafile: true,
    publicPath: '/__one/css/',
    naming: { entry: 'entry.[ext]', asset: '[name]-[hash].[ext]' },
    plugins: [
      {
        name: 'one:css-entry',
        setup(builder) {
          if (platform === 'native')
            builder.onResolve({ filter: /^[^#]/ }, ({ path, importer, kind }) => {
              if (kind !== 'url-token' || !importer.endsWith('.css')) return
              const resource = resolveStylesheetResource(path, importer, resolveResource)
              if (!resource) return
              const { file, suffix } = resource
              const key =
                '/__one/css/' +
                createHash('sha256')
                  .update(file)
                  .update('\0' + suffix)
                  .digest('hex')
              nativeAssets.set(key, { file, suffix })
              return { path: key, external: true }
            })
          builder.onResolve({ filter: /^\// }, ({ path, importer }) => {
            if (!importer.endsWith('.css')) return
            const url = path.split(/[?#]/, 1)[0]
            if (resolveResource(url, importer)?.publicPath)
              return { path, external: true }
          })
          builder.onResolve({ filter: /^one-css:entry$/ }, () => ({
            path: 'entry',
            namespace: 'one-css-entry',
          }))
          builder.onLoad({ filter: /^entry$/, namespace: 'one-css-entry' }, () => ({
            contents: `import styles from ${JSON.stringify(id)}; export default styles;`,
            loader: 'js',
          }))
        },
      },
      css.plugin,
    ],
  })
  if (!result.success) throw new AggregateError(result.logs, `CSS build failed: ${id}`)
  if (!result.metafile) throw new Error(`CSS build omitted metadata: ${id}`)
  return {
    outputs: result.outputs.map(({ path, kind, type }) => ({ path, kind, type })),
    inputs: [
      ...new Set([
        ...Object.keys(result.metafile.inputs),
        ...[...css.watchFiles.values()].flat(),
        ...[...nativeAssets.values()].map(({ file }) => file),
      ]),
    ],
    watchDirectories: [...new Set([...css.watchDirectories.values()].flat())],
    nativeAssets: Object.fromEntries(nativeAssets),
  }
}

export function createServerCss(): CompilerPlugin {
  const resolveCss = createModuleResolver()({
    conditionNames: ['style', 'import', 'default'],
    extensions: ['.css'],
  })
  const importedFromCss = new Set<string>()
  return {
    name: 'one:server-css',
    resolve(specifier, importer) {
      if (!importer.endsWith('.css')) return
      const target = specifier.split(/[?#]/, 1)[0]
      if (!target.endsWith('.css')) return
      const resolved = resolveCss(importer, target).path
      if (resolved) importedFromCss.add(resolved)
    },
    load: {
      filter: /\.css$/,
      run(id, _environment, kind) {
        if (kind === 'file' && !id.endsWith('.module.css') && !importedFromCss.has(id))
          return { contents: 'export default {}', loader: 'js' }
      },
    },
  }
}

type NativeStylesheets = {
  registry: string
  // links a compiled sheet's asset placeholders to their urls once at load
  assetLinker: string
  compile(source: string): Promise<Uint8Array>
  include?(file: string): boolean
  // ships a font as a file of the app and returns what its sheet holds instead of its bytes
  fontFile?(file: string): Uint8Array
}

export function createWebCss(
  root: string,
  publicDir?: string,
  native?: NativeStylesheets,
) {
  const assets = new Map<string, Blob>()
  const styles = new Map<string, string>()
  const plugin: CompilerPlugin = {
    name: 'one:web-css',
    load: {
      filter: /\.css$/,
      async run(id, environment, kind) {
        if (kind !== 'file' || (environment.platform !== 'web' && !native)) return
        if (native?.include && !native.include(id)) return
        if (environment.consumer === 'server' && !id.endsWith('.module.css')) {
          return { contents: 'export default {}', loader: 'js' }
        }
        const outdir = await mkdtemp(join(tmpdir(), 'one-css-'))
        try {
          const result = await buildStylesheet(
            id,
            outdir,
            root,
            publicDir ?? 'public',
            environment.mode,
            native ? 'native' : 'web',
          )
          const js = result.outputs.find((output) => output.kind === 'entry-point')
          const css = result.outputs.find((output) => output.type.startsWith('text/css'))
          if (!js || !css) throw new Error(`CSS build omitted output: ${id}`)
          let cssText = webSchemeColors(await readFile(css.path, 'utf8'))
          for (const output of result.outputs) {
            if (output === js || output === css) continue
            const url = `/__one/css/${posixSeparators(relative(outdir, output.path))}`
            const bytes = await readFile(output.path)
            if (native) {
              cssText = cssText.replaceAll(
                url,
                `data:${output.type};base64,${bytes.toString('base64')}`,
              )
            } else {
              assets.set(url, new Blob([bytes], { type: output.type }))
            }
          }
          if (!native && environment.consumer === 'client') styles.set(id, cssText)
          const compiled = native
            ? Buffer.from(
                // a face's bytes, or the name of its file, are part of its compiled sheet
                await native.compile(
                  cssText.replace(/@font-face\s*\{[^}]*\}/g, (rule) =>
                    rule.replace(/\/__one\/css\/[a-f0-9]{64}/g, (key) => {
                      const asset = result.nativeAssets[key]
                      if (!asset) return key
                      const bytes =
                        native.fontFile?.(asset.file) ?? readFileSync(asset.file)
                      return `data:font/${extname(asset.file).slice(1)};base64,${Buffer.from(bytes).toString('base64')}`
                    }),
                  ),
                ),
              )
            : undefined
          const pcssAssets = compiled
            ? Object.entries(result.nativeAssets)
                .filter(([key]) => compiled.includes(key))
                .map(
                  ([key, { file, suffix }]) =>
                    `[${JSON.stringify(key)}, require(${JSON.stringify(file + '?url')}), ${JSON.stringify(suffix)}]`,
                )
            : []
          const program = JSON.stringify(compiled?.toString('base64'))
          const linkedProgram = pcssAssets.length
            ? `linkStylesheetAssets(${program}, [${pcssAssets.join(', ')}])`
            : program
          const styleId = `one-style-${createHash('sha256').update(id).digest('hex')}`
          return {
            loader: 'js',
            contents:
              (await readFile(js.path, 'utf8')) +
              (native
                ? `\nimport { registerNativeStylesheet } from ${JSON.stringify(native.registry)};${pcssAssets.length ? `\nimport { linkStylesheetAssets } from ${JSON.stringify(native.assetLinker)};` : ''}\nregisterNativeStylesheet(${JSON.stringify(relative(root, id))}, ${linkedProgram}, "pcss");\n`
                : environment.consumer === 'client'
                  ? `\n{let style=document.getElementById(${JSON.stringify(styleId)});if(!style){style=document.createElement('style');style.id=${JSON.stringify(styleId)};document.head.appendChild(style)}style.textContent=${JSON.stringify(cssText)}}\n`
                  : ''),
            watchFiles: result.inputs
              .filter((path) => !path.startsWith('one-css-entry:'))
              .map((path) => resolve(path)),
            watchDirectories: result.watchDirectories,
          }
        } finally {
          await rm(outdir, { recursive: true, force: true })
        }
      },
    },
  }
  return { plugin, assets, styles }
}
