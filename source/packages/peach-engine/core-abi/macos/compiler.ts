import { existsSync, readFileSync, readdirSync } from 'node:fs'
import { readFile } from 'node:fs/promises'
import { createRequire } from 'node:module'
import { dirname, join } from 'node:path'
import {
  macSdkFacadeId,
  macSdkFacadeModule,
} from '../../../one-v3/native/apple/sdk/facades'
import { SOOTSIM_COMPAT_WRAPPER_REAL_PACKAGES } from '../../../peach-globals/src/guest-modules/wrapper-real-packages'
import type { CompilerPlugin } from '@one/bundler'

export function macCoreCompiler(
  repo: string,
  dependenciesRoot: string,
  installedFacades?: ReadonlyMap<string, string>,
): CompilerPlugin {
  const sdk = macSdkCompiler(
    join(repo, 'packages/one-v3/src/platform/sdk/iosRuntime.ui.ios.ts'),
    installedFacades,
  )
  const require = createRequire(join(dependenciesRoot, 'package.json'))
  // workspace packages the engine imports compile from this checkout's source,
  // since their published entries are build outputs
  const workspacePackages = new Map<string, string>()
  for (const name of readdirSync(join(repo, 'packages'))) {
    const manifest = join(repo, 'packages', name, 'package.json')
    if (existsSync(manifest))
      workspacePackages.set(
        JSON.parse(readFileSync(manifest, 'utf8')).name,
        dirname(manifest),
      )
  }
  function workspaceSource(specifier: string) {
    const parts = specifier.split('/')
    const name = parts.slice(0, specifier.startsWith('@') ? 2 : 1).join('/')
    const dir = workspacePackages.get(name)
    if (!dir) return
    const subpath = ['.', ...parts.slice(name.split('/').length)].join('/')
    const target: unknown = JSON.parse(readFileSync(join(dir, 'package.json'), 'utf8'))
      .exports?.[subpath]
    const source =
      typeof target === 'string'
        ? target
        : target && typeof target === 'object'
          ? (Reflect.get(target, 'macos') ??
            Reflect.get(target, 'react-native') ??
            Reflect.get(target, 'source') ??
            Reflect.get(target, 'default'))
          : undefined
    return typeof source === 'string' ? join(dir, source) : undefined
  }
  // the compat stubs import the real modules they wrap under internal names
  const realPackages = new Map<string, string>(
    Object.values(SOOTSIM_COMPAT_WRAPPER_REAL_PACKAGES).map((entry) => [
      entry.specifier,
      entry.packageName,
    ]),
  )
  return {
    ...sdk,
    name: 'peach-engine-module',
    resolve(specifier, importer, environment, kind) {
      const facade = sdk.resolve?.(specifier, importer, environment, kind)
      if (facade) return facade
      const real = realPackages.get(specifier)
      if (real) {
        const path = require.resolve
          .paths(real)
          ?.map((directory) => join(directory, real))
          .find(existsSync)
        if (!path) throw new Error('Missing native compatibility dependency: ' + real)
        return { kind: 'file', path }
      }
      const source = workspaceSource(specifier)
      if (source) return { kind: 'file', path: source }
    },
  }
}

let sdkJobs:
  | ReturnType<typeof import('../../../../src/helpers/mapLimit').createLimiter>
  | undefined

function macSdkCompiler(
  runtime: string,
  installedFacades?: ReadonlyMap<string, string>,
): CompilerPlugin {
  return {
    name: 'one-macos-sdk',
    resolve(specifier, importer) {
      const framework = macSdkFacadeModule(specifier)
      if (framework) return { kind: 'virtual', id: `apple-sdk/macos/${framework}.ts` }
      if (
        specifier === '@one/internal/apple-sdk-runtime' &&
        importer.startsWith('one-virtual:apple-sdk/macos/')
      )
        return { kind: 'file', path: runtime }
    },
    load: {
      filter: macSdkFacadeId,
      async run(id) {
        const framework = macSdkFacadeId.exec(id)?.[1]
        if (!framework) return
        if (installedFacades) {
          const file = installedFacades.get(framework + '.ts')
          if (!file) throw new Error(`The installed One runtime is missing: ${framework}`)
          return { contents: await readFile(file, 'utf8'), loader: 'ts' }
        }
        const [{ readSdkFacade }, { createLimiter }, { nativeBuildJobs }] =
          await Promise.all([
            import('../../../one-v3/native/apple/sdk-generator/app'),
            import('../../../../src/helpers/mapLimit'),
            import('../closure/objectCompiler'),
          ])
        // perf: a cold workspace started twelve Swift compilers on a three-core grant.
        sdkJobs ??= createLimiter(nativeBuildJobs())
        const contents = await sdkJobs(() => readSdkFacade(framework, 'macos'))
        return { contents, loader: 'ts' }
      },
    },
  }
}
