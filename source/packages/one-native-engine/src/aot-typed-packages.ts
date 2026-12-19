import { createHash } from 'node:crypto'
import { readFile } from 'node:fs/promises'
import { dirname, join } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'
import { installedPackageRoot, posixSeparators } from '@one/host-paths'
import { jsonArray, jsonObject, jsonRecord, jsonString } from './json'
import type { NativeAotGraph } from './types'

const sources = frameworkFile('packages/one-native-engine/typed')

// the installed package a module id belongs to, and the module's path inside it
export function installedModule(id: string) {
  const packageRoot = installedPackageRoot(id)
  if (!packageRoot) return
  const marker = '/node_modules/'
  return {
    packageRoot,
    name: packageRoot.slice(packageRoot.lastIndexOf(marker) + marker.length),
    path: posixSeparators(id).slice(packageRoot.length + 1),
  }
}

function parseFullTypesManifest(value: unknown, file: string) {
  if (
    !jsonObject(value) ||
    value.format !== 2 ||
    !jsonString(value.name) ||
    !jsonString(value.version) ||
    !jsonRecord(value.when, jsonString) ||
    !jsonArray(value.needs, jsonString) ||
    !jsonRecord(
      value.lay,
      (digest): digest is string => jsonString(digest) && /^[a-f0-9]{64}$/.test(digest),
    )
  )
    throw new Error(`Invalid AoT full-types manifest: ${file}`)
  return {
    name: value.name,
    version: value.version,
    when: value.when,
    lay: value.lay,
    needs: value.needs,
  }
}

export async function applyRegisteredAotSources(graph: NativeAotGraph) {
  const registry = new Map<
    string,
    { directory: string; manifest: ReturnType<typeof parseFullTypesManifest> }[]
  >()
  for await (const file of new Bun.Glob('**/full-types.json').scan({
    cwd: sources,
    absolute: true,
  })) {
    const manifest = parseFullTypesManifest(
      JSON.parse(await readFile(file, 'utf8')),
      file,
    )
    if (
      !Object.entries(manifest.when).every(
        ([key, value]) => graph.define[key] === JSON.stringify(value),
      )
    )
      continue
    const versions = registry.get(manifest.name) ?? []
    versions.push({ manifest, directory: dirname(file) })
    registry.set(manifest.name, versions)
  }
  const used = new Map<string, readonly string[]>()
  const packageVersions = new Map<string, Promise<string>>()
  const transpileJS = new Bun.Transpiler({ loader: 'js', minifyWhitespace: true })
  const transpileTS = new Bun.Transpiler({ loader: 'ts', minifyWhitespace: true })
  const modules = await Promise.all(
    graph.modules.map(async (module) => {
      if (module.loader !== 'js') return module
      const installed = installedModule(module.id)
      if (!installed) return module
      const { packageRoot, name, path } = installed
      const candidates = registry
        .get(name)
        ?.filter(({ manifest }) => Object.hasOwn(manifest.lay, path))
      if (!candidates?.length) return module
      const packageFile = join(packageRoot, 'package.json')
      let version = packageVersions.get(packageFile)
      if (!version) {
        version = readFile(packageFile, 'utf8').then((text) => {
          const manifest: unknown = JSON.parse(text)
          if (!jsonObject(manifest) || !jsonString(manifest.version))
            throw new Error(`Invalid package version: ${packageFile}`)
          return manifest.version
        })
        packageVersions.set(packageFile, version)
      }
      const installedVersion = await version
      const entry = candidates.find(
        ({ manifest }) => manifest.version === installedVersion,
      )
      if (!entry) return module
      const digest = createHash('sha256').update(module.contents).digest('hex')
      if (digest !== entry.manifest.lay[path] || module.map)
        throw new Error(
          `AoT full types for ${name}@${installedVersion} do not match ${module.id}`,
        )
      const sourcePath = join(entry.directory, 'lay', path)
      const contents = await readFile(sourcePath, 'utf8')
      if (
        transpileJS.transformSync(transpileTS.transformSync(contents)) !==
        transpileJS.transformSync(module.contents)
      )
        throw new Error(`AoT full types change the published JavaScript in ${sourcePath}`)
      used.set(name, entry.manifest.needs)
      return { ...module, sourcePath, contents, loader: 'ts' as const }
    }),
  )
  for (const [name, needs] of used) {
    for (const dependency of needs) {
      if (!used.has(dependency))
        throw new Error(
          `AoT full types for ${name} also require full types for ${dependency}`,
        )
    }
  }
  return { ...graph, modules }
}
