import { execFileSync } from 'node:child_process'
import { createHash, generateKeyPairSync, verify as verifySignature } from 'node:crypto'
import { cp, link, mkdir, readdir, readFile, rm, stat, writeFile } from 'node:fs/promises'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { chromium } from '@playwright/test'
import { launchReapedChrome } from '../../../packages/one-native-engine/src/reap-browser'
import { iosSdkFrameworks } from '../../../packages/peach-engine/core-abi/build/one-sdk'
import { compileOne, hostStandaloneTarget } from './compile-one'
import { enterOneBun } from './host-bun'
import { packNativeToolchain } from './pack-native'
import { fileSHA256, releaseRepo } from './rehearsal-receipt'
import { releasePinFor } from './release-store'

const [output, executable] = process.argv.slice(2)
if (!output)
  throw new Error(
    'usage: bun rehearse-standalone.ts <new directory outside Contrast> [compiled one]',
  )
await enterOneBun()
const root = resolve(output)
await mkdir(root)
const one = executable
  ? resolve(executable)
  : await compileOne(join(root, 'compiled'), hostStandaloneTarget())
console.log(`one executable: ${(await stat(one)).size} bytes`)
const clean = {
  PATH: join(root, 'empty-path'),
  HOME: join(root, 'home'),
  HOST: '127.0.0.1',
  // a Windows program needs these to start, find its home and open a socket
  ...(process.platform === 'win32' && {
    USERPROFILE: join(root, 'home'),
    LOCALAPPDATA: join(root, 'home/AppData/Local'),
    SystemRoot: process.env.SystemRoot,
    TEMP: process.env.TEMP,
    TMP: process.env.TMP,
  }),
}
await mkdir(clean.PATH)

function run(cwd: string, args: string[], env: NodeJS.ProcessEnv = clean) {
  const result = Bun.spawnSync([one, ...args], {
    cwd,
    env,
    stdout: 'pipe',
    stderr: 'pipe',
    timeout: 60_000,
  })
  const text = result.stdout.toString() + result.stderr.toString()
  if (result.exitCode !== 0)
    throw new Error(`one ${args.join(' ')} exited ${result.exitCode} in ${cwd}\n${text}`)
  return text
}

const starter = join(root, 'starter')
const started = performance.now()
run(root, ['create', starter])
console.log(
  `PASS one create with a fresh release cache in ${Math.round(performance.now() - started)} ms`,
)

await using browser =
  process.platform === 'win32'
    ? await chromium.launch({ channel: 'msedge' })
    : await launchReapedChrome((options) => chromium.launch(options))

async function verify(
  cwd: string,
  command: 'dev' | 'serve',
  title: string,
  {
    path = '/',
    missingPath,
    counter = true,
    edit,
  }: {
    path?: string
    missingPath?: string
    counter?: boolean
    edit?: { file: string; title: string }
  } = {},
) {
  const args = command === 'serve' ? [command, '--port', '0'] : [command]
  const start = performance.now()
  const server = Bun.spawn([one, ...args], {
    cwd,
    env: clean,
    stdout: 'pipe',
    stderr: 'inherit',
    timeout: 60_000,
  })
  try {
    const reader = server.stdout.pipeThrough(new TextDecoderStream()).getReader()
    let line = ''
    while (!line.includes('\n')) {
      const { value, done } = await reader.read()
      if (done) throw new Error(`one ${command} exited before listening in ${cwd}`)
      line += value
    }
    const url = new URL(path, line.slice(0, line.indexOf('\n')).trim())
    const ready = Math.round(performance.now() - start)
    if (missingPath) {
      const missing = await fetch(new URL(missingPath, url))
      if (missing.status !== 404) throw new Error(`one ${command} routed ${missingPath}`)
    }
    const response = await fetch(url)
    if (!response.ok || !(await response.text()).includes(title))
      throw new Error(`one ${command} did not render "${title}" (${response.status})`)
    await using page = await browser.newPage()
    const errors: string[] = []
    page.on('pageerror', (error) => errors.push(error.message))
    page.on('response', (response) => {
      if (response.status() >= 400 && !response.url().endsWith('/favicon.ico'))
        errors.push(`${response.status()} ${response.url()}`)
    })
    page.on('console', (message) => {
      if (
        message.type() === 'error' &&
        !message.text().startsWith('Failed to load resource')
      )
        errors.push(message.text())
    })
    let interactionError: unknown
    try {
      await page.goto(url.href)
      await page.getByRole('heading', { name: title, exact: true }).waitFor()
      if (counter) {
        await page.getByRole('button', { name: 'Count 0', exact: true }).click()
        await page.getByRole('button', { name: 'Count 1', exact: true }).waitFor()
      }
      if (edit) {
        const file = join(cwd, edit.file)
        const source = await readFile(file, 'utf8')
        await writeFile(file, source.replaceAll(title, edit.title))
        await page.getByRole('heading', { name: edit.title, exact: true }).waitFor()
        await writeFile(file, source)
        await page.getByRole('heading', { name: title, exact: true }).waitFor()
      }
    } catch (error) {
      if (!errors.length) throw error
      interactionError = error
    }
    if (errors.length)
      throw new Error(`one ${command} page errors: ${errors.join('\n')}`, {
        cause: interactionError,
      })
    console.log(
      `PASS one ${command} rendered${counter ? ' and hydrated' : ''}${edit ? ' and reloaded an edit in' : ''} ${cwd} (ready in ${ready} ms)`,
    )
  } finally {
    server.kill()
    await server.exited
  }
}

const counter = (title: string) => `import { useEffect, useState } from 'react'

export default function Home() {
  const [count, setCount] = useState(0)
  const [ready, setReady] = useState(false)
  useEffect(() => setReady(true), [])
  return (
    <main>
      <h1>${title}</h1>
      <button disabled={!ready} onClick={() => setCount(count + 1)}>Count {count}</button>
    </main>
  )
}
`

console.log(run(starter, ['check']).trim())
await verify(starter, 'dev', 'My One app', { counter: false })
run(starter, ['build'])
await verify(starter, 'serve', 'My One app', { counter: false })

const bare = join(root, 'bare')
await mkdir(join(bare, 'app'), { recursive: true })
const help = run(bare, ['--help'])
if (!help.includes('generate') || !help.includes('updates publish'))
  throw new Error('one --help did not show generation and update publishing')
console.log('PASS one --help')

const swift = join(root, 'swift-routes')
await mkdir(swift)
await cp(join(releaseRepo, 'examples/one-v3-routes/routes'), join(swift, 'routes'), {
  recursive: true,
})
run(bare, ['generate', '--root', swift])
for (const [file, expected] of [
  ['OneRoutes.swift', 'final class OneNavigation'],
  ['OneNativeApp.swift', 'makeOneNativeRoot()'],
  ['OneRoutes.kt', 'override val path: String = "/settings"'],
  ['routes.d.ts', '`/settings`'],
]) {
  if (!(await Bun.file(join(swift, 'generated', file)).text()).includes(expected))
    throw new Error(`one generate did not write the expected ${file}`)
}
console.log('PASS one generate wrote Swift, Kotlin and TypeScript routes')

if (process.platform === 'darwin' && process.arch === 'arm64') await verifyUpdates()

await writeFile(join(bare, 'app/index.tsx'), counter('Standalone app'))
console.log(run(bare, ['check']).trim())
await verify(bare, 'dev', 'Standalone app', {
  edit: { file: 'app/index.tsx', title: 'Edited app' },
})
run(bare, ['build'])
await verify(bare, 'serve', 'Standalone app')

const flat = join(root, 'flat')
await mkdir(flat)
await writeFile(join(flat, 'index.tsx'), counter('Standalone app'))
await writeFile(join(flat, 'about.page.tsx'), counter('Flat-root page'))
await writeFile(join(flat, 'Button.tsx'), counter('Shared component'))
run(flat, ['build'])
await verify(flat, 'serve', 'Flat-root page', { path: '/about', missingPath: '/Button' })

for (const cwd of [starter, bare, flat]) {
  const entries = await readdir(cwd)
  if (entries.includes('package.json') || entries.includes('node_modules'))
    throw new Error(`the standalone commands wrote npm dependencies in ${cwd}`)
}

// a third-party React library installed beside its own react copy must share the framework's
const library = join(root, 'library')
await mkdir(join(library, 'app'), { recursive: true })
await writeFile(
  join(library, 'package.json'),
  JSON.stringify({
    private: true,
    dependencies: {
      '@tanstack/react-query': '5.90.2',
      react: '19.3.0',
      typegpu: '0.12.7',
    },
  }),
)
const install = Bun.spawnSync([one, 'install'], {
  cwd: library,
  env: { ...clean, BUN_BE_BUN: '1' },
  stdout: 'inherit',
  stderr: 'inherit',
  timeout: 60_000,
})
if (install.exitCode !== 0) throw new Error('installing the third-party library failed')
await writeFile(
  join(library, 'app/index.tsx'),
  `import { QueryClient, QueryClientProvider, useQuery } from '@tanstack/react-query'
import { GPU } from 'one/game'
import { useEffect, useState } from 'react'

const client = new QueryClient()

function Counter() {
  const [count, setCount] = useState(0)
  const [ready, setReady] = useState(false)
  useEffect(() => setReady(true), [])
  const { data } = useQuery({ queryKey: ['title'], queryFn: () => 'Library app', initialData: 'Library app' })
  return (
    <main>
      <h1>{data}{GPU.f32.name.slice(0, 0)}</h1>
      <button disabled={!ready} onClick={() => setCount(count + 1)}>Count {count}</button>
    </main>
  )
}

export default function Home() {
  return (
    <QueryClientProvider client={client}>
      <Counter />
    </QueryClientProvider>
  )
}
`,
)
console.log(run(library, ['check']).trim())
run(library, ['build'])
await verify(library, 'serve', 'Library app')
await verify(library, 'dev', 'Library app')
console.log('PASS third-party React library shared the framework React')

async function verifyUpdates() {
  let origin = process.env.ONE_NATIVE_ORIGIN
  if (!origin) {
    const store = join(root, 'native-release')
    await mkdir(join(store, 'pins'), { recursive: true })
    await mkdir(join(store, 'archives'))
    const toolchain = await packNativeToolchain(store, iosSdkFrameworks)
    const sha256 = await fileSHA256(toolchain)
    await link(toolchain, join(store, 'archives', sha256 + '.tgz'))
    const sourceCommit = execFileSync('git', ['rev-parse', 'HEAD'], {
      cwd: releaseRepo,
      encoding: 'utf8',
    }).trim()
    await writeFile(
      join(store, 'pins', sourceCommit + '.json'),
      releasePinFor(
        sourceCommit,
        [{ path: toolchain, size: Bun.file(toolchain).size, sha256 }],
        [],
      ),
    )
    origin = pathToFileURL(store).href
  }

  const ota = join(root, 'ota')
  await mkdir(join(ota, 'app'), { recursive: true })
  await writeFile(join(ota, 'package.json'), JSON.stringify({ private: true }))
  await writeFile(join(ota, 'app/index.tsx'), counter('Standalone OTA update'))
  await writeFile(
    join(ota, 'one.config.ts'),
    `export default {
  app: { name: 'Standalone OTA' },
  native: { app: {
    ios: { bundleId: 'dev.one.standalone-ota' },
    updates: { url: 'https://updates.example.invalid', runtimeVersion: 'standalone' },
  } },
}`,
  )
  const { privateKey, publicKey } = generateKeyPairSync('ed25519')
  const key = join(root, 'rehearsal-signing-key.pem')
  await writeFile(key, privateKey.export({ type: 'pkcs8', format: 'pem' }), {
    mode: 0o600,
  })
  try {
    run(
      root,
      [
        'updates',
        'publish',
        '--root',
        'ota',
        '--out',
        'update',
        '--signing-key',
        'rehearsal-signing-key.pem',
        '--metadata',
        'rehearsal=true',
      ],
      {
        ...clean,
        ONE_NATIVE_ORIGIN: origin,
      },
    )
  } finally {
    await rm(key)
  }
  const update = join(root, 'update')
  const bytes = await readFile(join(update, 'manifest.json'))
  const hash = (content: Uint8Array) =>
    createHash('sha256').update(content).digest('base64url')
  const signature = await readFile(join(update, 'assets', hash(bytes) + '.sig'))
  const manifest = JSON.parse(bytes.toString('utf8'))
  const launch = await readFile(join(update, manifest.launchAsset.url))
  if (
    !verifySignature(null, bytes, publicKey, signature) ||
    manifest.bundleIdentifier !== 'dev.one.standalone-ota' ||
    manifest.runtimeVersion !== 'standalone' ||
    manifest.metadata.rehearsal !== true ||
    hash(launch) !== manifest.launchAsset.hash ||
    !launch.includes('Standalone OTA update')
  )
    throw new Error('one updates publish did not sign the expected app and manifest')
  console.log('PASS one updates publish signed the iOS update')

  const devServer = Bun.spawn([one, 'dev', '--port', '0'], {
    cwd: starter,
    env: { ...clean, ONE_NATIVE_ORIGIN: origin },
    stdout: 'pipe',
    stderr: 'inherit',
    timeout: 60_000,
  })
  try {
    const reader = devServer.stdout.pipeThrough(new TextDecoderStream()).getReader()
    let line = ''
    while (!line.includes('\n')) {
      const { value, done } = await reader.read()
      if (done) throw new Error('one dev exited before listening for Peach smoke test')
      line += value
    }
    const baseUrl = line.slice(0, line.indexOf('\n')).trim()
    const statusResponse = await fetch(new URL('/status', baseUrl))
    if (!statusResponse.ok)
      throw new Error(`one dev /status failed (${statusResponse.status})`)
    const statusJson: unknown = await statusResponse.json()
    if (
      typeof statusJson !== 'object' ||
      statusJson === null ||
      !('oneNativeBundlePath' in statusJson) ||
      statusJson.oneNativeBundlePath !== '/native.bundle?host=peach'
    )
      throw new Error(`unexpected one dev /status payload: ${JSON.stringify(statusJson)}`)
    const bundleResponse = await fetch(new URL('/native.bundle?host=peach', baseUrl))
    const bundleText = await bundleResponse.text()
    if (bundleResponse.status !== 200)
      throw new Error(
        `one dev /native.bundle?host=peach returned ${bundleResponse.status}: ${bundleText.slice(0, 300)}`,
      )
    if (
      !bundleText.includes('globalThis.__sootsimModulePaths=') ||
      !bundleText.includes('peachsim/one-tenant') ||
      !bundleText.includes('globalThis.__peachBundleConfig=')
    )
      throw new Error('one dev /native.bundle?host=peach is missing hosted Peach footers')
    console.log(
      'PASS one dev served /native.bundle?host=peach from packed native-compiler',
    )
  } finally {
    devServer.kill()
    await devServer.exited
  }
}
