import { execFileSync } from 'node:child_process'
import { copyFile, mkdir, rename, symlink, writeFile } from 'node:fs/promises'
import { homedir } from 'node:os'
import { basename, join } from 'node:path'
import { chromium, type Page } from '@playwright/test'
import { launchReapedChrome } from '../../../packages/one-native-engine/src/reap-browser'
import { findPrivatePackageLeaks } from '../../check/private-package-leak'
import { reservePort } from '../../lib/reserve-port'
import { compileOne, hostStandaloneTarget } from './compile-one'
import { packWeb } from './pack-web'
import { beginRehearsal, releaseRepo } from './rehearsal-receipt'
import { admitRelease, releaseBuildEnv } from './release-cpu'

function bun(cwd: string, args: string[], cliPrefix?: string) {
  const result = Bun.spawnSync([process.execPath, ...args], {
    cwd,
    env: {
      ...releaseBuildEnv(),
      PATH: process.env.PATH ?? '',
      HOME: homedir(),
      CI: '1',
      ONE_CLI_PREFIX: cliPrefix,
    },
    stdout: 'inherit',
    stderr: 'inherit',
  })
  if (result.exitCode !== 0) {
    throw new Error(`bun ${args.join(' ')} exited with ${result.exitCode} in ${cwd}`)
  }
}

async function manifest(dir: string, data: object) {
  await writeFile(join(dir, 'package.json'), JSON.stringify(data, null, 2) + '\n')
}

export async function install(dir: string, ...packages: string[]) {
  bun(dir, packages.length ? ['add', ...packages] : ['install'])
  const lock = await Bun.file(join(dir, 'bun.lock')).text()
  if (lock.includes('workspace:') || lock.includes(releaseRepo))
    throw new Error(`the install in ${dir} resolved a dependency from the checkout`)
}

async function verifyWeb(
  dir: string,
  title: string,
  interact: (page: Page) => Promise<void>,
  packageName: string,
  cliPrefix: string,
  command: 'serve' | 'dev' = 'serve',
) {
  if (command === 'serve') bun(dir, ['run', 'build'], cliPrefix)
  const one = join(dir, 'node_modules', packageName, 'bin/one.js')
  await observeRehearsedWeb(
    [one],
    dir,
    command,
    title,
    {
      ...releaseBuildEnv(),
      PATH: process.env.PATH ?? '',
      HOME: homedir(),
      CI: '1',
      HOST: '127.0.0.1',
      ONE_CLI_PREFIX: cliPrefix,
    },
    interact,
  )
}

export async function observeRehearsedWeb(
  executable: string[],
  dir: string,
  command: 'serve' | 'dev',
  title: string,
  env: NodeJS.ProcessEnv,
  interact?: (page: Page) => Promise<void>,
) {
  const port = command === 'dev' ? await reservePort() : 0
  const server = Bun.spawn([...executable, command, '--port', String(port)], {
    cwd: dir,
    env,
    stdout: 'pipe',
    stderr: 'inherit',
    timeout: 60_000,
  })
  try {
    const output = server.stdout.pipeThrough(new TextDecoderStream()).getReader()
    let line = ''
    while (!line.includes('\n')) {
      const { value, done } = await output.read()
      if (done) throw new Error(`one ${command} exited before listening in ${dir}`)
      line += value
    }
    const url = new URL(line.slice(0, line.indexOf('\n')))
    const response = await fetch(url)
    if (!response.ok || !(await response.text()).includes(title))
      throw new Error(`one ${command} did not render "${title}" (${response.status})`)
    const browser = await launchReapedChrome((options) => chromium.launch(options))
    try {
      const page = await browser.newPage()
      const errors: string[] = []
      page.on('pageerror', (error) => {
        errors.push(error.message)
        console.error(error.message)
      })
      await page.goto(url.href)
      await page.getByRole('heading', { name: title, exact: true }).waitFor()
      await interact?.(page)
      if (errors.length)
        throw new Error(`one ${command} raised browser errors: ${errors.join('\n')}`)
    } finally {
      await browser.close()
    }
  } finally {
    server.kill()
    await server.exited
  }
}

export async function tapStarterCounter(page: Page) {
  await page.getByRole('button', { name: 'Count 0', exact: true }).click()
  await page.getByRole('button', { name: 'Count 1', exact: true }).waitFor()
}

export async function packRehearsalWeb(root: string, deterministicStamp?: string) {
  return readRehearsalWeb(await packWeb(join(root, 'artifacts'), { deterministicStamp }))
}

export function readRehearsalWeb(artifact: string) {
  const manifest = (file: string) =>
    JSON.parse(
      execFileSync('tar', ['-xOzf', artifact, 'package/' + file], {
        encoding: 'utf8',
      }),
    )
  const {
    name,
    dependencies,
    optionalDependencies,
    peerDependencies,
    peerDependenciesMeta,
  } = manifest('package.json')
  if (
    Object.keys(dependencies ?? {}).length ||
    Object.keys(optionalDependencies ?? {}).length ||
    Object.keys(peerDependencies ?? {}).join() !== 'typegpu' ||
    Object.keys(peerDependenciesMeta ?? {}).join() !== 'typegpu' ||
    peerDependenciesMeta.typegpu?.optional !== true
  )
    throw new Error('the packed framework must declare only the optional typegpu peer')
  const { version: react } = manifest('dist-lib/node_modules/react/package.json')
  const framework = `file:../artifacts/${basename(artifact)}`
  return { artifact, name, react, framework }
}

export async function createStarter(
  root: string,
  { name, framework, artifact }: Awaited<ReturnType<typeof packRehearsalWeb>>,
) {
  const cliPrefix = join(root, 'cli')
  const bin = join(cliPrefix, 'bin')
  const compiled = await compileOne(bin, hostStandaloneTarget(), {
    tarball: artifact,
  })
  const one = join(bin, 'one')
  await rename(compiled, one)
  const creator = join(root, 'creator')
  await mkdir(creator)
  await manifest(creator, {
    private: true,
    dependencies: { [name]: framework },
  })
  await install(creator)
  const modules = join(creator, 'node_modules')
  for (const dependency of ['typegpu', 'react-native-web']) {
    if (await Bun.file(join(modules, dependency, 'package.json')).exists())
      throw new Error(`the framework installed ${dependency} in ${creator}`)
  }
  const leaks = findPrivatePackageLeaks(join(modules, name))
  if (leaks.length)
    throw new Error(`private package references: ${JSON.stringify(leaks)}`)

  const app = join(root, 'app')
  bun(creator, ['run', 'one', 'create', app, '--framework', framework], cliPrefix)
  await install(app)
  const { dependencies } = await Bun.file(join(app, 'package.json')).json()
  const directDependencies = Object.keys(dependencies ?? {})
  if (directDependencies.join() !== 'one')
    throw new Error(`the starter declares ${directDependencies.join(', ')}`)
  bun(app, ['run', 'check'], cliPrefix)
  return { app, one, cliPrefix }
}

// One's declarations under the strictest settings an app can choose, with the optional
// props it forwards, which exactOptionalPropertyTypes refuses where they are declared `?: T`
export async function checkStrictDeclarations(root: string, app: string) {
  const strict = join(root, 'strict-types')
  await mkdir(strict)
  await symlink(join(app, 'node_modules'), join(strict, 'node_modules'))
  await writeFile(
    join(strict, 'tsconfig.json'),
    JSON.stringify({
      extends: 'one/tsconfig/app',
      compilerOptions: {
        exactOptionalPropertyTypes: true,
        skipLibCheck: false,
      },
      include: ['index.tsx'],
    }),
  )
  await copyFile(
    join(
      releaseRepo,
      'packages/peach-conformance/src/assets/fonts/IBMPlexMono-Regular.ttf',
    ),
    join(strict, 'mono.ttf'),
  )
  await writeFile(
    join(strict, 'card.module.css'),
    `@font-face { font-family: Report; src: url('./mono.ttf') }
body { margin: 0 }
.card { width: 50vw; height: 50vh; background: #ff000080; font: 20px/30px Report; color: white }`,
  )
  await writeFile(
    join(strict, 'index.tsx'),
    `/** @jsxImportSource one */\nimport type { OneProjectOptions } from 'one'
import { Button } from 'one/ui'
import { renderToPixels } from 'one/headless'
import styles from './card.module.css'

export type Options = OneProjectOptions

export function Card(props: { onClick?: () => void; id?: string }) {
  return (
    <div onClick={props.onClick} id={props.id}>
      <Button>card</Button>
    </div>
  )
}

const size = { width: 320, height: 120 }
await renderToPixels(<img src="./missing.png" />, size).then(
  () => { throw new Error('Missing image did not reject') },
  error => { if (!String(error).includes('missing.png')) throw error },
)
for (const scale of [1, 2]) {
  const { width, height, rgba } = await renderToPixels(
    <div className={styles.card}>WWWWWW</div>, { ...size, scale },
  )
  const edge = (width * (height / 2 - 1) + width / 2) * 4
  if (width !== size.width * scale || height !== size.height * scale ||
      rgba.length !== width * height * 4 ||
      rgba.slice(edge - 4, edge + 4).join() !== '255,0,0,128,0,0,0,0')
    throw new Error('Expected straight RGBA through the last pixel of the card at ' + scale + 'x')
  let ink = 0
  for (let i = 1; i < rgba.length; i += 4)
    if (rgba[i]) ink = Math.max(ink, Math.floor(i / 4) % width)
  if (ink < 65 * scale || ink >= 80 * scale)
    throw new Error('Missing local font in the card at ' + scale + 'x')
}
`,
  )
  bun(strict, ['check', '--no-script', '--no-pretty', '--all', '-p', 'tsconfig.json'])
  return strict
}

export async function verifyStarterWeb(app: string, cliPrefix: string) {
  const title = 'My One app'
  const refreshedTitle = 'My refreshed One app'
  const file = join(app, 'components/Home.tsx')
  const source = await Bun.file(file).text()
  try {
    await verifyWeb(
      app,
      title,
      async (page) => {
        await tapStarterCounter(page)
        await writeFile(file, source.replace(title, refreshedTitle))
        await page.getByRole('heading', { name: refreshedTitle, exact: true }).waitFor()
        await page.getByRole('button', { name: 'Count 1', exact: true }).click()
        await page.getByRole('button', { name: 'Count 2', exact: true }).waitFor()
      },
      'one',
      cliPrefix,
      'dev',
    )
  } finally {
    await writeFile(file, source)
  }
  await verifyWeb(app, title, tapStarterCounter, 'one', cliPrefix)
}

export async function upgradeOne2(
  root: string,
  { name, react, framework }: Awaited<ReturnType<typeof packRehearsalWeb>>,
) {
  const legacy = join(root, 'legacy')
  await mkdir(join(legacy, 'app'), { recursive: true })
  const legacyDependencies = {
    one: '2.23.1',
    react,
    'react-dom': react,
    'react-native-web': '0.21.2',
  }
  const legacyManifest = {
    name: 'one-2-example',
    private: true,
    type: 'module',
  }
  const options =
    "{ config: { ensureTSConfig: false }, devtools: false, web: { defaultRenderMode: 'ssr' } }"
  const title = 'Existing One route'
  const route = `import { useLoader } from 'one'
import { useState } from 'react'

export async function loader() {
  return { title: ${JSON.stringify(title)} }
}

export default function Home() {
  const { title } = useLoader(loader)
  const [read, setRead] = useState(false)
  return (
    <main>
      <h1>{title}</h1>
      <button onClick={() => setRead(true)}>{read ? 'Read' : 'Mark as read'}</button>
    </main>
  )
}
`
  await writeFile(join(legacy, 'app/index+ssr.tsx'), route)
  await writeFile(
    join(legacy, 'vite.config.ts'),
    `import { one } from 'one/vite'
export default { plugins: [one(${options})] }
`,
  )
  await manifest(legacy, {
    ...legacyManifest,
    scripts: { build: 'one build --platform web' },
    dependencies: legacyDependencies,
  })
  await install(legacy)
  bun(legacy, ['run', 'build'])

  await writeFile(join(legacy, 'one.config.ts'), `export default ${options}\n`)
  await rename(join(legacy, 'vite.config.ts'), join(legacy, 'vite.config.ts.one2'))
  await rename(join(legacy, 'dist'), join(legacy, 'dist-v2'))
  await manifest(legacy, {
    ...legacyManifest,
    scripts: {
      build: `./node_modules/${name}/bin/one.js build`,
      serve: `./node_modules/${name}/bin/one.js serve`,
    },
    dependencies: { ...legacyDependencies, [name]: framework },
  })
  await install(legacy)
  return { dir: legacy, route, title, packageName: name }
}

export async function verifyUpgrade(
  { dir, title, route, packageName }: Awaited<ReturnType<typeof upgradeOne2>>,
  cliPrefix: string,
) {
  await verifyWeb(
    dir,
    title,
    async (page) => {
      if ((await Bun.file(join(dir, 'app/index+ssr.tsx')).text()) !== route)
        throw new Error('the upgrade changed the original route')
      await page.getByRole('button', { name: 'Mark as read', exact: true }).click()
      await page.getByRole('button', { name: 'Read', exact: true }).waitFor()
    },
    packageName,
    cliPrefix,
  )
}

if (import.meta.main) {
  const [output, ...extra] = process.argv.slice(2)
  if (!output || extra.length)
    throw new Error('usage: bun rehearse-web.ts <new directory outside Contrast>')
  admitRelease(import.meta.path)
  const rehearsal = await beginRehearsal(output)
  const web = await packRehearsalWeb(rehearsal.root)
  await rehearsal.addArchives([web.artifact])
  await rehearsal.pass(1, 'packed the web framework and CLI')
  const { app, cliPrefix } = await createStarter(rehearsal.root, web)
  await rehearsal.pass(3, 'created, installed and checked the external starter')
  await verifyStarterWeb(app, cliPrefix)
  await rehearsal.pass(4, 'verified starter rendering, hydration and Fast Refresh')
  const legacy = await upgradeOne2(rehearsal.root, web)
  await rehearsal.pass(7, 'upgraded the One 2 app with the same framework archive')
  await verifyUpgrade(legacy, cliPrefix)
  rehearsal.verifySource()
  await rehearsal.pass(8, 'server-rendered and hydrated the original route and loader')
}
