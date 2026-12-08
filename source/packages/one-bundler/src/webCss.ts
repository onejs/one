import { execFile } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { mkdtemp, readFile, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { extname, join, relative, resolve, sep } from 'node:path'
import { promisify } from 'node:util'
import { bunExecutable, bunEnvironment } from './bunProcess'
import { webSchemeColors } from './cssSyntax'
import { frameworkModule } from './frameworkFiles'
import type { CompilerPlugin } from './types'
import type { buildStylesheet } from './webCssBuild'

type CssBuildOutput = Awaited<ReturnType<typeof buildStylesheet>>

type NativeStylesheets = {
  registry: string
  // links a compiled sheet's asset placeholders to their urls once at load
  assetLinker: string
  compile(source: string): Promise<Uint8Array>
  include?(file: string): boolean
}

export function createWebCss(
  root: string,
  publicDir?: string,
  native?: NativeStylesheets,
) {
  const assets = new Map<string, Blob>()
  const styles = new Map<string, string>()
  const execute = promisify(execFile)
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
          const args: Parameters<typeof buildStylesheet> = [
            id,
            outdir,
            root,
            publicDir ?? 'public',
            environment.mode,
            native ? 'native' : 'web',
          ]
          let result: CssBuildOutput
          // the browser dev graph loads styles outside a bun build hook.
          if (
            environment.name === 'web' &&
            environment.consumer === 'client' &&
            !native
          ) {
            const { buildStylesheet } = await import('./webCssBuild')
            result = await buildStylesheet(...args)
          } else {
            const { stdout } = await execute(
              bunExecutable,
              [frameworkModule('packages/one-bundler/src/webCssBuild'), ...args],
              { env: bunEnvironment(), maxBuffer: 8 * 1024 * 1024 },
            )
            result = JSON.parse(stdout)
          }
          const js = result.outputs.find((output) => output.kind === 'entry-point')
          const css = result.outputs.find((output) => output.type.startsWith('text/css'))
          if (!js || !css) throw new Error(`CSS build omitted output: ${id}`)
          let cssText = webSchemeColors(await readFile(css.path, 'utf8'))
          for (const output of result.outputs) {
            if (output === js || output === css) continue
            const url = `/__one/css/${relative(outdir, output.path).split(sep).join('/')}`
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
                // a face's bytes are part of its compiled sheet
                await native.compile(
                  cssText.replace(/@font-face\s*\{[^}]*\}/g, (rule) =>
                    rule.replace(/\/__one\/css\/[a-f0-9]{64}/g, (key) => {
                      const asset = result.nativeAssets[key]
                      if (!asset) return key
                      const bytes = readFileSync(asset.file).toString('base64')
                      return `data:font/${extname(asset.file).slice(1)};base64,${bytes}`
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
