import { readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'

// the API app Swift packages compile against, under one/ios, built as module OneSwiftPackages
export const swiftPackageSources = [
  'OneSwiftPackage.swift',
  'OneNativeSourceDispatch.swift',
  'OneAppIntentsDispatch.swift',
  'NativeSource/OneNativeSourceEvents.swift',
]
// the directory of the clang module those sources import, inside the services directory
export const swiftPackagesBridge = 'one-swift-packages'

export function oneSwiftHostDependencies(
  ios: string,
  roots: string[],
  hostDeclarations: Record<string, string>,
) {
  const declarations = new Map(Object.entries(hostDeclarations))
  const extensions = new Map<string, string[]>()
  for (const file of readdirSync(ios, { recursive: true, encoding: 'utf8' })) {
    // the package API is its own module, which every caller imports
    if (
      !file.endsWith('.swift') ||
      file.includes('Tests/') ||
      swiftPackageSources.includes(file)
    )
      continue
    const path = join(ios, file)
    const source = readFileSync(path, 'utf8')
    for (const match of source.matchAll(
      /\b(?:func|class|struct|enum|protocol|typealias)\s+([Oo]ne[A-Z]\w+)/g,
    ))
      if (!declarations.has(match[1])) declarations.set(match[1], path)
    for (const [, name] of source.matchAll(
      /^\s*(?:\w+ +)?extension\s+([Oo]ne[A-Z]\w*)/gm,
    )) {
      const paths = extensions.get(name)
      if (paths) paths.push(path)
      else extensions.set(name, [path])
    }
  }
  const selected = new Set(roots)
  for (const file of selected)
    for (const match of readFileSync(file, 'utf8').matchAll(/\b[Oo]ne[A-Z]\w+/g)) {
      const dependency = declarations.get(match[0])
      if (dependency) selected.add(dependency)
      for (const extension of extensions.get(match[0]) ?? []) selected.add(extension)
    }
  return [...selected].filter((file) => !roots.includes(file))
}
