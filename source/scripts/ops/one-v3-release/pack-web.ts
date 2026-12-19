import { execFileSync } from 'node:child_process'
import { cp, mkdir, realpath, writeFile } from 'node:fs/promises'
import { isBuiltin } from 'node:module'
import { dirname, extname, isAbsolute, join, relative, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { build } from 'esbuild'
import { exportRuntimeDirectory } from '../../../packages/one-bundler/src/webStage'
import framework from '../../../packages/one-v3/package.json'
import { oneBrowserKernels } from '../../../packages/peach-engine/core-abi/closure/build-gestures'
import { publicOriginReceipt } from '../../check/private-package-leak'
import {
  emitOneAppTypes,
  oneTypeExports,
  isNestedModule,
  packedFrameworkFiles,
  packedPath,
} from './emit-app-types'
import { generateCapabilities } from './generate-capabilities'
import { oxcVendorPath, packOxc } from './pack-oxc'
import { copyVendorLicenses } from './vendor-licenses'

const repo = resolve(import.meta.dir, '../../..')
const workspace = join(repo, 'packages')
const frameworkDir = join(workspace, 'one-v3')
const frameworkFiles = join(workspace, 'one-bundler/src/frameworkFiles.ts')
const webResolution = Symbol()
// workspace packages the toolchain imports by name; their files pass the same allowlist
const workspaceImports = new Set([
  '@contrast/runtime-delivery',
  '@one/bundler',
  '@one/host-paths',
  '@one/native-engine',
  '@one/route-manifest',
  '@one/runtime',
  '@peach/globals',
  'peach-engine',
  'peach-kit',
  'peachsim',
])
const peers = new Set(['react', 'react-dom', 'scheduler', 'typegpu'])
const bundledPackages = new Set(['react-refresh/runtime', 'tinyest-for-wgsl'])
const bundledDependency = /\/node_modules\/(?:react-refresh|tinyest(?:-for-wgsl)?)\//

// a path below the repository in its `/` form, which the packed layout and its allowlist read
export function repoRelative(file: string) {
  return posixSeparators(relative(repo, file))
}

// the specifier a packed module or manifest reaches a packed file by, on every host
export function packageSpecifier(directory: string, file: string) {
  const local = posixSeparators(relative(directory, file))
  return local.startsWith('.') ? local : './' + local
}

export function isBundledDependency(importer: string) {
  return bundledDependency.test(posixSeparators(importer))
}

// where a source file lands below the packed dist-lib
export function emittedPath(dist: string, input: string) {
  const path = packedPath(repoRelative(input))
  if (input.endsWith('.mjs')) return join(dist, path)
  return join(
    dist,
    path.endsWith('.json') ? path + '.js' : path.replace(/\.[cm]?[jt]sx?$/, '.js'),
  )
}

export async function stageWebPackage(
  stage: string,
  options: {
    cli: 'bundled' | 'installed'
    writeOriginsTo?: string
    deterministicStamp?: string
    nativeReleaseCommit?: string
  },
) {
  // the docs introduction is the package's description and README
  const introduction = await Bun.file(join(frameworkDir, 'docs/README.md')).text()
  const description = introduction.match(/^description: "(.+)"$/m)?.[1]
  const overview = introduction.match(/^## Overview\n[\s\S]*?(?=^## .+ layers$)/m)?.[0]
  if (!description || !overview)
    throw new Error(
      'expected a description and an Overview before the layers section in docs/README.md',
    )
  generateCapabilities(true)
  const dist = join(stage, 'dist-lib')
  const readManifest = (dir: string) => Bun.file(join(dir, 'package.json')).json()
  const sourcePackages = [
    'contrast-runtime-delivery',
    'one-bundler',
    'one-native-engine',
    'one-route-manifest',
    'one-runtime',
    'one-v3',
  ]
  const resolveEntry = (path: string) => Bun.resolveSync(path, repo)
  const webTool = resolveEntry('./packages/one-native-engine/src/webCli')
  const devtools = 'packages/one-native-engine/src/devtools'
  const stageEmbedFile = join(dist, 'one-stage.js')
  const exports: Record<
    string,
    string | { types: string; browser?: string; default?: string }
  > = {}
  const typeExports = oneTypeExports().types
  const staticFiles = new Set<string>()
  const webEntries = new Set<string>()
  for (const [name, entry] of Object.entries(framework.exports)) {
    const targets = typeof entry === 'string' ? { default: entry } : entry
    const fallback = 'default' in targets ? targets.default : undefined
    if (typeof entry === 'string' && (name === './package.json' || name === './docs/*')) {
      exports[name] = entry
      continue
    }
    if (name.startsWith('./tsconfig/')) {
      exports[name] = `./types/tsconfig/${name.slice('./tsconfig/'.length)}.json`
      continue
    }
    if (fallback?.endsWith('.json')) {
      exports[name] = fallback
      staticFiles.add(fallback)
      continue
    }

    const result: { types: string; browser?: string; default?: string } = {
      types: './types/' + typeExports.get(name),
    }
    exports[name] = result

    // these entry points are loaded by the native compiler or the Stage companion
    if (
      !fallback ||
      /^\.\/(?:ios|android|linux)\//.test(name) ||
      fallback.includes('.native.') ||
      name === './swift-layout' ||
      name === './stage/worker'
    )
      continue
    if (name === './stage/embed.js') {
      result.default = packageSpecifier(stage, stageEmbedFile)
      continue
    }
    if ('browser' in targets) {
      if (typeof targets.browser !== 'string')
        throw new Error(`Expected a browser export path for ${name}`)
      const file = join(frameworkDir, targets.browser)
      webEntries.add(file)
      result.browser = packageSpecifier(stage, emitted(file))
    }
    const file = join(frameworkDir, fallback)
    webEntries.add(file)
    result.default = packageSpecifier(stage, emitted(file))
  }
  const roots = [
    webTool,
    ...webEntries,
    ...['entry.mjs', 'devtools.mjs', 'source-inspector.mjs'].map((file) =>
      join(repo, devtools, file),
    ),
    ...[
      'one-bundler/src/clientRequestContext',
      'one-bundler/src/clientStyles',
      'one-bundler/src/fileAssets',
      'one-bundler/src/generateStaticPages',
      'one-native-engine/src/client',
      'one-native-engine/src/moduleLoader',
      'one-native-engine/src/runtime',
      'one-route-manifest/src/manifest',
      'one-v3/src/keyboard/index.web',
      'one-v3/src/jsx-runtime',
      'one-v3/src/jsx-dev-runtime',
      'one-v3/src/platform/web/jsx-runtime',
      'one-v3/src/platform/web/jsx-dev-runtime',
      'one-v3/src/stage/Stage',
      'one-v3/src/stage/webPage',
      'one-v3/src/stage/webWorkerApp',
      'one-v3/src/testing/headlessPage',
    ].map((path) => resolveEntry('./packages/' + path)),
  ]
  function emitted(input: string) {
    return emittedPath(dist, input)
  }
  await mkdir(stage, { recursive: true })
  for (const { module, request, build } of oneBrowserKernels) {
    const packed = join(dirname(emitted(module)), request)
    await mkdir(dirname(packed), { recursive: true })
    await cp(build(), packed)
  }
  await packOxc(repo, dist)
  const inputs = new Set(roots)
  let pending = [...inputs]
  const receipt: Record<string, unknown> = {}
  const stageEmbed = await build({
    absWorkingDir: repo,
    entryPoints: ['packages/one-v3/src/stage/embed.ts'],
    outfile: stageEmbedFile,
    platform: 'browser',
    format: 'iife',
    bundle: true,
    minify: true,
    target: 'es2024',
    legalComments: 'inline',
    write: false,
    metafile: true,
  })
  Object.assign(
    receipt,
    JSON.parse(publicOriginReceipt(stageEmbed.metafile, stageEmbed.outputFiles, stage))
      .outputs,
  )
  await mkdir(dist, { recursive: true })
  await writeFile(stageEmbedFile, stageEmbed.outputFiles[0].contents)
  const vendorInputs = new Set<string>()
  if (options.cli === 'bundled') {
    const exportDist = join(stage, exportRuntimeDirectory, 'dist-lib')
    const directory = join(exportDist, 'packages/one-bundler/src')
    const legacy = [
      {
        source: 'scripts/ops/one-v3-release/resolve-export-module.ts',
        name: 'resolveModule',
        exports: 'createModuleResolver',
      },
      {
        source: 'packages/one-native-engine/src/cssExportSyntax.ts',
        name: 'cssSyntax',
        exports: 'scanStylesheet, webSchemeColors',
      },
      {
        source: 'scripts/ops/one-v3-release/typegpu-export.ts',
        name: 'shaderSyntax',
        exports: 'parseShader',
      },
    ]
    const bundle = await build({
      absWorkingDir: repo,
      entryPoints: legacy.map(({ source, name }) => ({
        in: source,
        out: name,
      })),
      outdir: directory,
      outExtension: { '.js': '.cjs' },
      alias: { 'css-tree': 'css-tree/dist/csstree.esm' },
      platform: 'node',
      format: 'cjs',
      bundle: true,
      minify: true,
      keepNames: true,
      legalComments: 'inline',
      metafile: true,
      plugins: [
        {
          name: 'one-export-parser',
          setup(builder) {
            builder.onResolve({ filter: /^@one\/bundler\/oxc$/ }, () => ({
              path: './oxc.js',
              external: true,
            }))
          },
        },
      ],
    })
    await Promise.all(
      legacy.map(({ name, exports }) =>
        writeFile(
          join(directory, name + '.js'),
          `import compat from './${name}.cjs'\nexport const { ${exports} } = compat\n`,
        ),
      ),
    )
    await copyVendorLicenses(
      repo,
      join(exportDist, 'vendor/licenses'),
      new Set(
        Object.keys(bundle.metafile.inputs).filter((input) =>
          input.includes('node_modules/'),
        ),
      ),
    )
  }
  async function buildSources(entries: string[], extension: '.js' | '.mjs') {
    if (entries.length === 0) return
    const result = await build({
      absWorkingDir: repo,
      entryPoints: entries.map((input) => {
        const output = relative(dist, emitted(input))
        return { in: input, out: output.slice(0, -extname(output).length) }
      }),
      outdir: dist,
      outExtension: { '.js': extension },
      bundle: true,
      format: 'esm',
      platform: 'neutral',
      resolveExtensions: [
        '.web.tsx',
        '.web.ts',
        '.web.jsx',
        '.web.js',
        '.tsx',
        '.ts',
        '.jsx',
        '.js',
        '.mjs',
        '.cjs',
        '.json',
      ],
      jsx: 'automatic',
      minify: true,
      legalComments: 'inline',
      sourcemap: false,
      write: false,
      metafile: true,
      plugins: [
        {
          name: 'one-release-modules',
          setup(builder) {
            builder.onLoad({ filter: /\/frameworkFiles\.ts$/ }, ({ path }) =>
              path === frameworkFiles
                ? {
                    contents: packedFrameworkFiles("join(import.meta.dir, '../../..')"),
                    loader: 'js',
                  }
                : undefined,
            )
            builder.onResolve(
              { filter: /./ },
              async ({ path, importer, resolveDir, kind, pluginData }) => {
                if (
                  kind === 'entry-point' ||
                  pluginData === webResolution ||
                  path.startsWith('data:')
                )
                  return
                if (
                  bundledPackages.has(path) ||
                  (isBundledDependency(importer) &&
                    (path === 'tinyest' || path.startsWith('.')))
                )
                  return
                if (
                  path.endsWith('.wasm?url') &&
                  oneBrowserKernels.some(
                    ({ module, request }) =>
                      importer === module && path === request + '?url',
                  )
                )
                  return { path, external: true }
                if (path === 'bun' || isBuiltin(path)) return { path, external: true }
                const fromDirectory = dirname(emitted(importer))
                const parts = path.split('/')
                const name = parts.slice(0, path.startsWith('@') ? 2 : 1).join('/')
                const localImport = path.startsWith('.') || isAbsolute(path)
                if (localImport || workspaceImports.has(name)) {
                  let resolved: string
                  if (localImport) {
                    const result = await builder.resolve(path, {
                      resolveDir,
                      kind,
                      pluginData: webResolution,
                    })
                    if (result.errors.length) return { errors: result.errors }
                    resolved = result.path
                  } else {
                    resolved = Bun.resolveSync(path, resolveDir)
                  }
                  const dependency = await realpath(resolved)
                  const from = repoRelative(dependency)
                  if (
                    !sourcePackages.some((dir) =>
                      from.startsWith('packages/' + dir + '/'),
                    )
                  )
                    throw new Error(`web release cannot ship ${from}`)
                  if (!from.startsWith(oxcVendorPath + '/') && !inputs.has(dependency)) {
                    inputs.add(dependency)
                    pending.push(dependency)
                  }
                  return {
                    path: packageSpecifier(fromDirectory, emitted(dependency)),
                    external: true,
                  }
                }
                if (!peers.has(name)) throw new Error(`web release must bundle ${name}`)
                return { path, external: true }
              },
            )
          },
        },
      ],
    })
    const origins = JSON.parse(
      publicOriginReceipt(result.metafile, result.outputFiles, stage),
    )
    Object.assign(receipt, origins.outputs)
    for (const input of Object.keys(result.metafile.inputs))
      if (input.includes('node_modules/')) vendorInputs.add(input)
    const writes = await Promise.allSettled(
      result.outputFiles.map(async (file) => {
        await mkdir(dirname(file.path), { recursive: true })
        await writeFile(file.path, file.contents)
      }),
    )
    for (const write of writes) if (write.status === 'rejected') throw write.reason
  }
  while (pending.length) {
    const wave = pending
    pending = []
    await buildSources(
      wave.filter((file) => !file.endsWith('.mjs')),
      '.js',
    )
    await buildSources(
      wave.filter((file) => file.endsWith('.mjs')),
      '.mjs',
    )
  }

  await copyVendorLicenses(repo, join(dist, 'vendor/licenses'), vendorInputs)
  await cp(join(repo, devtools, 'LICENSE'), join(dist, devtools, 'LICENSE'))
  const nativeTemplates = join(
    dist,
    packedPath(repoRelative(join(frameworkDir, 'native'))),
  )
  await mkdir(nativeTemplates, { recursive: true })
  await cp(
    join(frameworkDir, 'native/OneNativeApp.swift'),
    join(nativeTemplates, 'OneNativeApp.swift'),
  )
  await emitOneAppTypes(join(stage, 'types'))
  for (const file of staticFiles) {
    const destination = join(stage, file)
    await mkdir(dirname(destination), { recursive: true })
    await cp(join(frameworkDir, file), destination)
  }
  for (const [name, destination] of [
    ['react', join(dist, 'node_modules/react')],
    ['react-dom', join(dist, 'node_modules/react-dom')],
    ['scheduler', join(dist, 'node_modules/scheduler')],
  ] as const) {
    const source = await realpath(join(repo, 'node_modules', name))
    await cp(source, destination, {
      recursive: true,
      filter: (file) => !isNestedModule(source, file),
    })
  }
  const sourceCommit =
    options.nativeReleaseCommit ??
    execFileSync('git', ['rev-parse', 'HEAD'], {
      cwd: repo,
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
  await writeFile(join(stage, 'types/stamp'), options.deterministicStamp ?? sourceCommit)
  await writeFile(
    join(stage, 'native-release.json'),
    JSON.stringify({ sourceCommit }) + '\n',
  )
  await cp(join(frameworkDir, 'docs'), join(stage, 'docs'), {
    recursive: true,
  })
  await writeFile(
    join(stage, 'README.md'),
    `# One\n\n${description}\n\n## Install\n\n\`\`\`sh\ncurl -fsSL https://onestack.dev/install.sh | sh\n\`\`\`\n\n${overview.replace(/\]\((?![a-z]+:)([^)]+)\.md\)/g, '](https://onestack.dev/docs/$1)')}See [onestack.dev](https://onestack.dev) and [the documentation](https://onestack.dev/docs).\n`,
  )
  const starter = join(repo, 'examples/one-v3-starter')
  for (const file of [
    'AGENTS.md',
    'one.config.ts',
    'routes/_layout.web.tsx',
    'routes/index.tsx',
    'components/Home.css',
    'components/Home.tsx',
    'tests/home.one.test.ts',
  ]) {
    const destination = join(stage, 'starter', file)
    await mkdir(dirname(destination), { recursive: true })
    await cp(join(starter, file), destination)
  }
  await cp(join(starter, 'stage'), join(stage, 'starter-stage'), {
    recursive: true,
  })
  await mkdir(join(stage, 'bin'), { recursive: true })
  const cli = options.cli === 'bundled' ? 'bin/one.js' : 'bin/one'
  const revision = sourceCommit.slice(0, 7)
  const version = framework.version.includes(revision)
    ? framework.version
    : `${framework.version} (${revision})`
  const command =
    options.cli === 'bundled'
      ? `#!/usr/bin/env bun
import { cp } from 'node:fs/promises'
import { runOne } from ${JSON.stringify(packageSpecifier(join(stage, 'bin'), emitted(webTool)))}
const root = new URL('../', import.meta.url)
await runOne(process.argv.slice(2), {
  root,
  metadata: { version: ${JSON.stringify(version)} },
  copyTypes: (destination) => cp(new URL('types', root), destination, { recursive: true }),
})
`
      : `#!/bin/sh
unset BUN_BE_BUN
cli="\${ONE_CLI_PREFIX:-\$HOME/.local}/bin/one"
if [ ! -x "$cli" ]; then
  echo "One CLI not found at $cli. Install it with:" >&2
  echo "  curl -fsSL https://onestack.dev/install.sh | sh" >&2
  exit 1
fi
exec "$cli" "$@"
`
  await writeFile(join(stage, cli), command, { mode: 0o755 })
  await writeFile(
    join(stage, 'package.json'),
    JSON.stringify(
      {
        name: framework.name,
        version: framework.version,
        description,
        license: 'MIT',
        private: true,
        type: 'module',
        sideEffects: ['**/*.css'],
        exports,
        // npm 11 drops a bin written as ./bin/one when it publishes
        bin: { one: cli },
        peerDependencies: {
          typegpu: (await readManifest(join(repo, 'node_modules/typegpu'))).version,
        },
        peerDependenciesMeta: {
          typegpu: framework.peerDependenciesMeta.typegpu,
        },
        files: [
          'bin',
          'dist-lib',
          'docs',
          'native-release.json',
          'starter',
          'starter-stage',
          'types',
          ...staticFiles,
        ],
      },
      null,
      2,
    ) + '\n',
  )
  if (options.writeOriginsTo) {
    await writeFile(
      options.writeOriginsTo,
      JSON.stringify({
        version: 1,
        outputs: Object.fromEntries(
          Object.entries(receipt).sort(([a], [b]) => a.localeCompare(b)),
        ),
      }),
    )
  }
  return stage
}

export async function packWeb(
  output: string,
  options: {
    deterministicStamp?: string
    nativeReleaseCommit?: string
  } = {},
) {
  await mkdir(output)
  const stage = await stageWebPackage(join(output, 'package'), {
    cli: 'installed',
    writeOriginsTo: join(output, 'web-origins.json'),
    deterministicStamp: options.deterministicStamp,
    nativeReleaseCommit: options.nativeReleaseCommit,
  })
  const [name] = JSON.parse(
    execFileSync(
      'npm',
      ['pack', '--ignore-scripts', '--json', '--pack-destination', output],
      { cwd: stage, encoding: 'utf8', windowsHide: true },
    ),
  )
  return join(output, name.filename)
}

if (import.meta.main) {
  const output = process.argv[2]
  if (!output) throw new Error('usage: bun pack-web.ts <empty output directory>')
  console.log(await packWeb(resolve(output)))
}
