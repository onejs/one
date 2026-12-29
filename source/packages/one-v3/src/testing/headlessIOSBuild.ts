import { mkdir, writeFile } from 'node:fs/promises'
import { bunExecutable } from '@one/bundler/bun-process'
import { frameworkFile } from '@one/bundler/framework-files'
import { dirname, join, resolve } from '@one/bundler/host-paths'
import { buildCoreAppRelease } from '@one/native-engine/bundle-app'
import { lazySdkFacadeGlobals } from '@one/native-engine/sdk-facade-globals'
import { installBackgroundWorkers } from 'peach-engine/core-abi/native/background-workers'
import { generateIOSApp } from '../build/iosApp'
import { prepareHeadless } from './headlessDriver'
import type { CompilerPlugin } from '@one/bundler'

export function prepareHeadlessIOS(root: string, runtime?: string) {
  return prepareHeadless(root, runtime, {
    build: (outdir) => buildHeadlessIOS(root, outdir),
    installWorkers: (entry) => installBackgroundWorkers(false, entry),
  })
}

async function buildHeadlessIOS(root: string, outdir: string) {
  const output = join(outdir, 'ios')
  await mkdir(output)
  const app = await generateIOSApp(root, output, { defer: true, wasm: true })
  const entry = join(output, 'headless-ios-entry.ts')
  const page = frameworkFile('packages/one-v3/src/testing/headlessIOSPage.ts')
  await writeFile(
    entry,
    `import { registerHeadlessIOS } from ${JSON.stringify(page)}
registerHeadlessIOS(() => import(${JSON.stringify(app.entry)}).then(({ start }) => start()), ${JSON.stringify(app.schemes[0])})
`,
  )
  // the builds that need no apple framework, by the path a relative import resolves to
  const wasmModules = new Map(
    [
      ...['animation', 'kernel-client', 'kernel-validation', 'motion', 'transport'].map(
        (name) => 'packages/one-runtime/src/value/' + name,
      ),
      'packages/one-runtime/src/core/web/dom-svg',
      'packages/one-v3/src/platform/network/backend',
    ].map((module) => [frameworkFile(module), frameworkFile(module + '.ts')]),
  )
  const markdown = frameworkFile('packages/one-v3/src/markdown/index.browser.ts')
  const host: CompilerPlugin = {
    name: 'one-headless-wasm',
    syntax: lazySdkFacadeGlobals,
    resolve(specifier, importer) {
      if (specifier === 'one/markdown') return { kind: 'file', path: markdown }
      const path = specifier.startsWith('peach-engine/')
        ? frameworkFile('packages/' + specifier)
        : specifier.startsWith('.')
          ? resolve(dirname(importer), specifier)
          : undefined
      const wasm = path && wasmModules.get(path)
      if (wasm) return { kind: 'file', path: wasm }
    },
  }
  const release = await buildCoreAppRelease({
    root,
    dependencyRoot: frameworkFile('.'),
    entry,
    appEntry: app.entry,
    bun: bunExecutable,
    output,
    platform: 'ios',
    routerRoot: app.routerRoot,
    oneOptions: app.options,
    linkedSwiftRoutes: false,
    host,
  })
  await Promise.all([
    writeFile(join(outdir, 'client.js'), release.code),
    ...Array.from(release.workerEntries ?? [], ([name, code]) =>
      writeFile(join(outdir, name), code),
    ),
  ])
  return { entry: 'client.js', css: [], routeCss: {} }
}
