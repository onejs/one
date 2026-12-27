import { execFileSync } from 'node:child_process'
import { mkdir, mkdtemp, rename, rm } from 'node:fs/promises'
import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { packedFrameworkFiles } from './emit-app-types'
import {
  hostStandaloneTarget,
  releaseBun,
  standaloneTargets,
  type StandaloneTarget,
  windowsStandaloneTarget,
} from './host-bun'
import { admitRelease } from './release-cpu'

export {
  hostStandaloneTarget,
  standaloneTargets,
  type StandaloneTarget,
} from './host-bun'

export interface CompileOneOptions {
  tarball?: string
  version?: string
  channel?: string
  origin?: string
}

function defaultPreviewVersion() {
  const sha = execFileSync('git', ['rev-parse', '--short=7', 'HEAD'], {
    encoding: 'utf8',
  }).trim()
  return `3.0.0-preview.${sha}`
}

export async function compileOne(
  output: string,
  target: StandaloneTarget,
  options: CompileOneOptions = {},
) {
  const host = hostStandaloneTarget()
  const hostCompiler = releaseBun(host)
  const [compiler, template] = await Promise.all([
    hostCompiler,
    target === host ? hostCompiler : releaseBun(target),
  ])
  const directory = resolve(output)
  await mkdir(directory, { recursive: true })
  let tarball = options.tarball
  if (!tarball) {
    const { packWeb } = await import('./pack-web')
    tarball = await packWeb(join(directory, 'artifacts'))
  }
  const standalone = {
    version: options.version ?? defaultPreviewVersion(),
    channel: options.channel ?? 'preview',
  }
  const origin = options.origin
    ? `process.env.ONE_CLI_ORIGIN ??= ${JSON.stringify(options.origin + '/one-cli')}
process.env.ONE_NATIVE_ORIGIN ??= ${JSON.stringify(options.origin + '/one-native')}`
    : ''
  const windows = target === windowsStandaloneTarget
  const staging = await mkdtemp(join(directory, '.one-build-'))
  try {
    const tar = Bun.gunzipSync(await Bun.file(tarball).bytes())
    await new Bun.Archive(tar).extract(staging)
    const framework = join(staging, 'package')
    const bundler = join(framework, 'dist-lib/packages/one-bundler/src')
    await Bun.write(
      join(bundler, 'frameworkFiles.js'),
      packedFrameworkFiles(
        JSON.stringify((windows ? 'B:/~BUN' : '/$bunfs') + '/root/package/dist-lib'),
      ),
    )

    const types = join(framework, 'types')
    const paths = [...new Bun.Glob('**/*').scanSync({ cwd: types, dot: true })].sort()
    const entries = await Promise.all(
      paths.map(async (path): Promise<[string, Uint8Array]> => [
        path,
        await Bun.file(join(types, path)).bytes(),
      ]),
    )
    await Bun.Archive.write(
      join(framework, 'types.tar.gz'),
      Object.fromEntries(entries),
      {
        compress: 'gzip',
      },
    )
    const stamp = await Bun.file(join(types, 'stamp')).bytes()
    await rm(types, { recursive: true })
    await mkdir(types)
    await Bun.write(join(types, 'stamp'), stamp)

    // keep compiled entry paths distinct from the raw framework assets
    const entry = join(staging, 'one-entry.js')
    const worker = join(staging, 'one-oxc-worker.js')
    await Bun.write(
      entry,
      `import { mkdir } from 'node:fs/promises'
import { runOne } from './package/dist-lib/packages/one-native-engine/src/webCli.js'
const root = new URL('./package/', import.meta.url)
${origin}
await runOne(process.argv.slice(2), {
  root,
  metadata: ${JSON.stringify(standalone)},
  async copyTypes(destination) {
    await mkdir(destination, { recursive: true })
    await new Bun.Archive(Bun.file(new URL('types.tar.gz', root))).extract(destination)
  },
})
`,
    )
    await Bun.write(
      worker,
      `import './package/dist-lib/packages/one-bundler/src/oxcWorker.js'\n`,
    )
    const name = `one-${target.slice('bun-'.length)}${windows ? '.exe' : ''}`
    const compiled = join(staging, name)
    const built = Bun.spawn(
      [
        compiler,
        '--no-env-file',
        'build',
        '--compile',
        '--splitting',
        '--root',
        staging,
        '--compile-autoload-package-json',
        '--compile-autoload-tsconfig',
        '--no-compile-autoload-dotenv',
        '--asset',
        framework,
        `--target=${target}`,
        `--compile-executable-path=${template}`,
        entry,
        worker,
        '--outfile',
        compiled,
      ],
      { cwd: staging, stdout: 'inherit', stderr: 'inherit' },
    )
    const status = await built.exited
    if (status !== 0)
      throw new Error(`bun build --compile for ${target} exited ${status}`)
    const executable = join(directory, name)
    await rename(compiled, executable)
    return executable
  } finally {
    await rm(staging, { recursive: true, force: true })
  }
}

function resolveTarget(raw: string): StandaloneTarget | undefined {
  const normalized = raw.startsWith('bun-') ? raw : `bun-${raw}`
  const targets: readonly StandaloneTarget[] = [
    ...standaloneTargets,
    windowsStandaloneTarget,
  ]
  return targets.find((name) => name === normalized)
}

if (import.meta.main) {
  const { positionals, values } = parseArgs({
    allowPositionals: true,
    options: {
      version: { type: 'string' },
      channel: { type: 'string' },
      tarball: { type: 'string' },
    },
  })
  const [output, ...rawTargets] = positionals
  const requested = rawTargets.length > 0 ? rawTargets : ['bun-darwin-arm64']
  const targets = [...standaloneTargets, windowsStandaloneTarget]
  const selected = requested.map(resolveTarget)
  if (!output || selected.some((target) => !target))
    throw new Error(
      `usage: bun compile-one.ts <output directory> [${targets.map((t) => t.slice('bun-'.length)).join('|')} ...] [--version <v>] [--channel <preview|latest>] [--tarball <tgz>]`,
    )
  admitRelease(import.meta.path)
  const directory = resolve(output)
  await mkdir(directory, { recursive: true })
  let tarball = values.tarball ? resolve(values.tarball) : undefined
  if (!tarball && selected.length > 1) {
    const { packWeb } = await import('./pack-web')
    tarball = await packWeb(join(directory, 'artifacts'))
  }
  for (const target of selected) {
    console.log(
      await compileOne(directory, target!, {
        version: values.version,
        channel: values.channel,
        tarball,
      }),
    )
  }
}
