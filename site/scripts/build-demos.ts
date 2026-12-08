// Builds self-contained static web demos for onestack.dev into public/demos/:
//   - public/demos/oneamp/   (OneAmp music player with skins, EQ, playlist, .wsz drop)
//   - public/demos/tidekeep/ (Tidekeep 3D WebGPU tower-defense game on one/game)
//
// Run from apps/onestack.dev:
//   bun scripts/build-demos.ts [--contrast <path-to-contrast-repo>]
import { execFileSync } from 'node:child_process'
import { cpSync, existsSync, mkdirSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, relative, resolve } from 'node:path'
import { build, type Plugin } from 'esbuild'

const siteRoot = resolve(import.meta.dir, '..')
const args = process.argv.slice(2)
const contrastIdx = args.indexOf('--contrast')
const contrastRoot = resolve(
  (contrastIdx >= 0 ? args[contrastIdx + 1] : undefined) ??
    process.env.CONTRAST_ROOT ??
    '/Volumes/Mini-1TB/contrast',
)

if (!existsSync(join(contrastRoot, 'examples/one-v3-oneamp'))) {
  throw new Error(`Contrast examples not found at ${contrastRoot}`)
}

const demosRoot = join(siteRoot, 'public/demos')
const oneampOut = join(demosRoot, 'oneamp')
const tidekeepOut = join(demosRoot, 'tidekeep')

async function buildOneAmp() {
  const srcRoot = join(contrastRoot, 'examples/one-v3-oneamp')
  rmSync(oneampOut, { recursive: true, force: true })
  mkdirSync(join(oneampOut, 'skins/oneamp'), { recursive: true })
  cpSync(join(srcRoot, 'public/skins/oneamp'), join(oneampOut, 'skins/oneamp'), {
    recursive: true,
  })
  mkdirSync(join(oneampOut, 'skins/cobalt'), { recursive: true })
  cpSync(join(srcRoot, 'public/skins/cobalt'), join(oneampOut, 'skins/cobalt'), {
    recursive: true,
  })

  const stylesheets: Plugin = {
    name: 'oneamp-stylesheets',
    setup(on) {
      on.onLoad({ filter: /\.css$/ }, async ({ path }) => {
        const css = JSON.stringify(await Bun.file(path).text())
        return {
          resolveDir: dirname(path),
          loader: 'js',
          contents: `const s = document.createElement('style'); s.textContent = ${css}; document.head.append(s);`,
        }
      })
    },
  }

  const publicRoot = join(srcRoot, 'public')
  const assetUrls: Plugin = {
    name: 'oneamp-asset-urls',
    setup(on) {
      on.onResolve({ filter: /\?url$/ }, ({ path, resolveDir }) => ({
        path: join(resolveDir, path.slice(0, -'?url'.length)),
        namespace: 'oneamp-asset-url',
      }))
      on.onLoad({ filter: /.*/, namespace: 'oneamp-asset-url' }, ({ path }) => {
        const rel = relative(publicRoot, path).replaceAll('\\', '/')
        return {
          contents: `export default ${JSON.stringify(`./${rel}`)}`,
          loader: 'js',
          resolveDir: dirname(path),
        }
      })
    },
  }

  // Keep public site track titles free of internal codenames
  const cleanLibraryTitle: Plugin = {
    name: 'oneamp-public-titles',
    setup(on) {
      on.onLoad({ filter: /examples\/one-v3-oneamp\/player\/library\.ts$/ }, async ({ path }) => {
        const raw = await Bun.file(path).text()
        return {
          contents: raw.replace('OneAmp - Peach Fuzz Overture', 'OneAmp - Sunlit Overture'),
          loader: 'ts',
          resolveDir: dirname(path),
        }
      })
    },
  }

  const entrySource = `
import { SkinProvider, type Skin } from 'one/skin'
import { useEffect, useState, type DragEvent } from 'react'
import { createRoot } from 'react-dom/client'
import { Player } from ${JSON.stringify(join(srcRoot, 'player/Player.tsx'))}
import { oneampSheet, oneampSkin } from ${JSON.stringify(join(srcRoot, 'skin/oneamp.ts'))}
import { droppedSkin, importDroppedSkin } from ${JSON.stringify(join(srcRoot, 'skin/wsz.ts'))}

const params = new URL(location.href).searchParams
const initialSkin = params.get('skin') === 'cobalt' ? 'Cobalt' : params.get('skin') === 'plain' ? 'Plain' : 'Classic'
const compact = params.get('compact') === '1'

function OneAmpEmbed() {
  const [skins, setSkins] = useState<Record<string, Skin | null>>(() => ({
    Classic: oneampSkin(2, false),
    Cobalt: oneampSkin(2, true),
    Plain: null,
  }))
  const [name, setName] = useState<string>(initialSkin)
  const [crt, setCrt] = useState(params.get('crt') === '1')
  const [dropping, setDropping] = useState(false)

  useEffect(() => {
    const onMessage = (event: MessageEvent) => {
      if (event.data?.type === 'oneamp:skin' && typeof event.data.name === 'string') {
        setName(event.data.name)
      }
      if (event.data?.type === 'oneamp:crt' && typeof event.data.enabled === 'boolean') {
        setCrt(event.data.enabled)
      }
    }
    window.addEventListener('message', onMessage)
    return () => window.removeEventListener('message', onMessage)
  }, [])

  const skin = skins[name] ?? null

  const onDrop = async (event: DragEvent<HTMLElement>) => {
    event.preventDefault()
    setDropping(false)
    const file = event.dataTransfer.files[0]
    if (!file) return
    const dropped = await droppedSkin(file)
    const imported = await importDroppedSkin(dropped, oneampSheet, 2)
    setSkins((current) => ({ ...current, [dropped.name]: imported }))
    setName(dropped.name)
  }

  return (
    <main
      onDragOver={(e) => {
        e.preventDefault()
        setDropping(true)
      }}
      onDragLeave={() => setDropping(false)}
      onDrop={onDrop}
      style={{
        minHeight: '100vh',
        display: 'flex',
        flexDirection: 'column',
        alignItems: 'center',
        justifyContent: 'flex-start',
        gap: 14,
        padding: compact ? 14 : 24,
        boxSizing: 'border-box',
        background: '#121212',
        color: '#e8e8e8',
        fontFamily: '-apple-system, Inter, system-ui, sans-serif',
        position: 'relative',
      }}
    >
      <div
        style={{
          display: 'flex',
          alignItems: 'center',
          gap: 6,
          flexWrap: 'wrap',
          justifyContent: 'center',
          flexShrink: 0,
          padding: 4,
          borderRadius: 999,
          background: 'rgba(255,255,255,0.06)',
          border: '1px solid rgba(255,255,255,0.08)',
        }}
      >
        {Object.keys(skins).map((key) => {
          const active = key === name
          return (
            <button
              key={key}
              type="button"
              onClick={() => setName(key)}
              style={{
                border: 0,
                borderRadius: 999,
                padding: '5px 12px',
                fontSize: 12,
                fontWeight: 500,
                cursor: 'pointer',
                background: active ? '#eab308' : 'transparent',
                color: active ? '#141208' : 'rgba(255,255,255,0.78)',
                transition: 'background-color 120ms ease, color 120ms ease',
              }}
            >
              {key}
            </button>
          )
        })}
        <span style={{ width: 1, height: 14, background: 'rgba(255,255,255,0.14)', margin: '0 2px' }} />
        <button
          type="button"
          onClick={() => setCrt((v) => !v)}
          aria-pressed={crt}
          style={{
            border: 0,
            borderRadius: 999,
            padding: '5px 12px',
            minWidth: 68,
            textAlign: 'center',
            fontSize: 12,
            fontWeight: 500,
            cursor: 'pointer',
            background: crt ? 'rgba(126, 231, 199, 0.2)' : 'transparent',
            color: crt ? '#7ee7c7' : 'rgba(255,255,255,0.72)',
          }}
        >
          CRT {crt ? 'On' : 'Off'}
        </button>
      </div>

      <div
        style={{
          flex: 1,
          display: 'flex',
          alignItems: 'center',
          justifyContent: 'center',
          width: '100%',
        }}
      >
        <div
          style={{
            position: 'relative',
            borderRadius: 10,
            overflow: 'hidden',
            boxShadow: dropping
              ? '0 0 0 2px #eab308, 0 24px 60px rgba(0,0,0,0.55)'
              : '0 24px 60px rgba(0,0,0,0.55)',
            transition: 'box-shadow 140ms ease',
          }}
        >
          {skin ? (
            <SkinProvider skin={skin}>
              <Player />
            </SkinProvider>
          ) : (
            <Player />
          )}
          {crt && (
            <div
              aria-hidden="true"
              style={{
                position: 'absolute',
                inset: 0,
                pointerEvents: 'none',
                background:
                  'repeating-linear-gradient(to bottom, rgba(0,0,0,0) 0px, rgba(0,0,0,0) 1px, rgba(0,0,0,0.28) 2px, rgba(0,0,0,0.28) 3px)',
                mixBlendMode: 'multiply',
              }}
            />
          )}
        </div>
      </div>

      <div style={{ flexShrink: 0, fontSize: 12, color: 'rgba(255,255,255,0.52)', textAlign: 'center' }}>
        Press Play for live audio, open EQ or PL, or drop a .wsz skin file anywhere here.
      </div>
    </main>
  )
}

const host = document.getElementById('root')
if (host) createRoot(host).render(<OneAmpEmbed />)
`

  // OneAmp only uses Button, Slider, Toggle — omit the syntax highlighter grammar bundle
  const omitHighlighter: Plugin = {
    name: 'oneamp-omit-highlighter',
    setup(on) {
      on.onResolve({ filter: /^@pierre\/highlights$/ }, () => ({
        path: '@pierre/highlights',
        namespace: 'oneamp-noop',
      }))
      on.onLoad({ filter: /.*/, namespace: 'oneamp-noop' }, () => ({
        contents:
          'export const StreamTokenizer = class {}; export const codeToTokens = () => []; export const isSupportedLanguage = () => false; export default {};',
        loader: 'js',
      }))
    },
  }

  const fallbackModules = '/Volumes/Mini-1TB/worktrees/contrast-cut-ios-chat-push-pop-49-91ms-72c0/node_modules'
  const res = await build({
    stdin: {
      contents: entrySource,
      resolveDir: contrastRoot,
      loader: 'tsx',
      sourcefile: 'oneamp-embed.tsx',
    },
    bundle: true,
    minify: true,
    format: 'esm',
    target: 'es2024',
    jsx: 'automatic',
    nodePaths: existsSync(fallbackModules) ? [fallbackModules] : [],
    outfile: join(oneampOut, 'oneamp.js'),
    plugins: [stylesheets, assetUrls, cleanLibraryTitle, omitHighlighter],
    banner: {
      js: 'globalThis.process ??= { env: {} };',
    },
    define: {
      'process.env.NODE_ENV': '"production"',
      'process.env.ONE_PLATFORM': '"web"',
      'process.env.ONE_REACT_RUNTIME': '""',
      'process.env.ONE_STYLE_MEDIA': '""',
    },
  })

  if (res.errors.length > 0) {
    throw new Error(`OneAmp build failed: ${res.errors.map((e) => e.text).join('\n')}`)
  }

  writeFileSync(
    join(oneampOut, 'index.html'),
    `<!doctype html>
<html lang="en">
  <head>
    <meta charset="utf-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1" />
    <title>OneAmp — Live One v3 Demo</title>
    <style>
      html, body { margin: 0; padding: 0; background: #121212; overflow-x: hidden; }
      @media (max-width: 570px) { #root { zoom: 0.65; } }
    </style>
  </head>
  <body>
    <div id="root"></div>
    <script type="module" src="./oneamp.js"></script>
  </body>
</html>
`,
  )
  console.log(`Built OneAmp demo -> ${oneampOut}`)
}

async function buildTidekeep() {
  rmSync(tidekeepOut, { recursive: true, force: true })
  const env = { ...process.env }
  // Fall back to a worktree node_modules if @pierre/highlights is not installed in primary contrast
  const fallbackModules = '/Volumes/Mini-1TB/worktrees/contrast-cut-ios-chat-push-pop-49-91ms-72c0/node_modules'
  if (!existsSync(join(contrastRoot, 'node_modules/@pierre/highlights')) && existsSync(fallbackModules)) {
    env.NODE_PATH = env.NODE_PATH ? `${env.NODE_PATH}:${fallbackModules}` : fallbackModules
  }

  execFileSync(
    'bun',
    [
      join(contrastRoot, 'packages/one-native-engine/src/webCli.ts'),
      'export',
      '--root',
      join(contrastRoot, 'examples/tidekeep'),
      '--outdir',
      tidekeepOut,
      '--base-path',
      '/demos/tidekeep',
    ],
    { cwd: contrastRoot, env, stdio: 'inherit' },
  )

  // Normalize /demos/tidekeep/index.html -> /demos/tidekeep/ before router hydration
  // so both one dev (exact public file serving) and static hosts match Tidekeep's index route.
  const indexHtmlPath = join(tidekeepOut, 'index.html')
  if (existsSync(indexHtmlPath)) {
    const html = await Bun.file(indexHtmlPath).text()
    const normalize = `<script>if(location.pathname.endsWith('/index.html'))history.replaceState(null,'',location.pathname.slice(0,-10))</script>`
    writeFileSync(indexHtmlPath, html.replace('<head>', `<head>${normalize}`))
  }

  // Copy Tidekeep key art for crisp static hero / card previews without booting WebGPU on load
  const keyArt = join(contrastRoot, 'examples/tidekeep/assets/key-art.webp')
  if (existsSync(keyArt)) {
    mkdirSync(join(siteRoot, 'public/hero'), { recursive: true })
    cpSync(keyArt, join(siteRoot, 'public/hero/tidekeep.webp'))
  }
  console.log(`Built Tidekeep demo -> ${tidekeepOut}`)
}

const onlyIdx = args.indexOf('--only')
const only = onlyIdx >= 0 ? args[onlyIdx + 1] : undefined
if (!only || only === 'oneamp') await buildOneAmp()
if (!only || only === 'tidekeep') await buildTidekeep()
