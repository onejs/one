import { createHash } from 'node:crypto'
import { build } from 'bun'
import { createBunPlugin } from './bun'
import { postcssPlugin } from './postcss'
import { createResourcePathResolver, resolveStylesheetResource } from './resourcePath'

export async function buildStylesheet(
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
              if (kind !== 'internal' || !importer.endsWith('.css')) return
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

if (import.meta.main) {
  const [, , id, outdir, root, publicDir, mode, platform] = process.argv
  if (!id || !outdir || !root)
    throw new Error('CSS compiler needs a source and output directory')
  if (mode !== 'development' && mode !== 'production')
    throw new Error('CSS compiler needs a build mode')
  process.stdout.write(
    JSON.stringify(
      await buildStylesheet(
        id,
        outdir,
        root,
        publicDir ?? 'public',
        mode,
        platform === 'native' ? 'native' : 'web',
      ),
    ),
  )
}
