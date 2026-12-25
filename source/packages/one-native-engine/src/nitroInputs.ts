import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  lstatSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  readlinkSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join, relative } from '@one/bundler/host-paths'

// the simulator Swift SDK models iOS 27.1, matching the native graph SDK version.
export const ONE_SDK_DEFINES = ['ONE_IOS_26_SDK', 'ONE_IOS_27_SDK', 'ONE_IOS_27_1_SDK']

type OneService = { name: string; spec: string; language: 'swift' | 'c++' }
const catalogs = new Map<string, OneService[]>()
export function readOneServiceSpecs(platform: string, apple: string): OneService[] {
  const key = platform + '\0' + apple
  const cached = catalogs.get(key)
  if (cached) return cached
  const registry = readFileSync(
    join(apple, 'nitrogen/generated/ios/OneAutolinking.mm'),
    'utf8',
  )
  const names = new Set(
    [...registry.matchAll(/registerHybridObjectConstructor\(\s*"(\w+)"/g)].map(
      (match) => match[1],
    ),
  )
  const services: OneService[] = []
  for (const file of readdirSync(join(platform, 'specs')).sort()) {
    if (!file.endsWith('.nitro.ts')) continue
    const spec = join(platform, 'specs', file)
    const source = readFileSync(spec, 'utf8')
    for (const match of source.matchAll(
      /interface\s+(\w+)\s+extends\s+HybridObject\s*<\s*\{\s*ios:\s*['"](swift|c\+\+)['"]/g,
    )) {
      const [, name, language] = match
      if (!names.has(name)) continue
      if (language !== 'swift' && language !== 'c++')
        throw new Error('invalid One service language')
      services.push({ name, spec, language })
      names.delete(name)
    }
  }
  if (names.size) throw new Error('One service specs missing: ' + [...names].join(', '))
  catalogs.set(key, services)
  return services
}

export function oneSpecFiles(specs: string[]) {
  const files = new Set<string>()
  function visit(source: string) {
    if (files.has(source)) return
    files.add(source)
    for (const match of readFileSync(source, 'utf8').matchAll(
      /from\s+['"](\.[^'"]+)['"]/g,
    )) {
      const path = join(dirname(source), match[1])
      const dependency = [
        path + '.ts',
        path + '.tsx',
        path + '.d.ts',
        join(path, 'index.ts'),
        join(path, 'index.d.ts'),
      ].find(existsSync)
      if (!dependency) throw new Error('One spec dependency missing: ' + path)
      visit(dependency)
    }
  }
  for (const spec of specs) visit(spec)
  return files
}

export type OneSwiftImplementation = { source: string; className: string }

// the lines the platform compiles
function activeSwift(source: string, isMacOS: boolean): string {
  const lines: string[] = []
  const stack: Array<{ parentActive: boolean; active: boolean; matched: boolean }> = []
  const isActive = () => stack.length === 0 || stack[stack.length - 1]!.active
  const evalCondition = (expr: string): boolean | undefined => {
    const trimmed = expr.trim()
    if (trimmed === 'os(macOS)' || trimmed === '!os(iOS)') return isMacOS
    if (trimmed === 'os(iOS)' || trimmed === '!os(macOS)') return !isMacOS
    return undefined
  }
  for (const line of source.split('\n')) {
    const trimmed = line.trim()
    if (trimmed.startsWith('#if ')) {
      const parentActive = isActive()
      const cond = evalCondition(trimmed.slice(4))
      const active = parentActive && cond !== false
      stack.push({ parentActive, active, matched: cond === true })
      continue
    }
    if (trimmed.startsWith('#elseif ')) {
      const top = stack[stack.length - 1]
      if (top) {
        const cond = evalCondition(trimmed.slice(8))
        top.active = top.parentActive && !top.matched && cond !== false
        if (cond === true) top.matched = true
      }
      continue
    }
    if (trimmed === '#else') {
      const top = stack[stack.length - 1]
      if (top) top.active = top.parentActive && !top.matched
      continue
    }
    if (trimmed === '#endif') {
      stack.pop()
      continue
    }
    if (isActive()) lines.push(line)
  }
  return lines.join('\n')
}

export function oneSwiftServiceInputs(
  ios: string,
  names: string[],
  options: {
    isMacOS: boolean
    hasModule: (module: string) => boolean
    updatesLauncher: string
    react?: { root: string; linked: string[] }
    platformImplementations?: ReadonlyMap<string, OneSwiftImplementation>
  },
) {
  const { isMacOS, hasModule, react, updatesLauncher, platformImplementations } = options
  const keyboardFiles = names.includes('OneKeyboard')
    ? readdirSync(join(ios, 'Keyboard'), { recursive: true, encoding: 'utf8' }).map(
        (file) => join(ios, 'Keyboard', file),
      )
    : []
  const files = readdirSync(ios, { recursive: true, encoding: 'utf8' })
    .filter((file) => file.endsWith('.swift') && !file.includes('Tests/'))
    .map((file) => join(ios, file))
  const platformSources = [...(platformImplementations?.values() ?? [])].map(
    ({ source }) => source,
  )
  const contents = new Map(
    [...files, ...platformSources].map((file) => [file, readFileSync(file, 'utf8')]),
  )
  const declarations = new Map<string, string>()
  for (const [file, source] of contents)
    for (const match of source.matchAll(
      /\b(?:class|struct|enum|protocol|typealias|func|var)\s+((?:Hybrid|One|one)[A-Z]\w*)/g,
    ))
      declarations.set(match[1], file)
  const nativeFiles = ['.', 'Nitro'].flatMap((directory) =>
    readdirSync(join(ios, directory))
      .filter((file) => /\.(h|m|mm)$/.test(file))
      .map((file) => join(ios, directory, file)),
  )
  const keyboardNative = keyboardFiles.filter(
    (file) => file.includes('/objc/') && /\.(h|m|mm)$/.test(file),
  )
  nativeFiles.push(...keyboardNative)
  const nativeImplementations = new Map<string, string>()
  const serviceSources = new Map<string, { swift: string[]; native: string[] }>()
  for (const file of nativeFiles) {
    if (!/\.mm?$/.test(file)) continue
    const source = readFileSync(file, 'utf8')
    if (!react && /\bRCT_EXPORT_MODULE\s*\(/.test(source)) continue
    nativeImplementations.set(file, source)
  }
  const headers = new Map<string, string>()
  for (const file of nativeFiles.filter((file) => file.endsWith('.h')))
    for (const match of readFileSync(file, 'utf8').matchAll(/\b(One\w+)\s*\(/g))
      headers.set(match[1], file)
  const swiftSources = new Set<string>()
  const sources = new Set<string>()
  const bridgeHeaders = new Set<string>()
  const available: string[] = []
  const unavailable = new Map<string, string>()
  for (const name of names) {
    if (name === 'OneUpdates') {
      const swift = [join(ios, 'Nitro/HybridOneUpdates.swift'), updatesLauncher]
      for (const file of swift) swiftSources.add(file)
      serviceSources.set(name, { swift, native: [] })
      available.push(name)
      continue
    }
    const className = platformImplementations?.get(name)?.className ?? 'Hybrid' + name
    const pending = [declarations.get(className)]
    const selected = new Set<string>()
    const selectedHeaders = new Set<string>()
    const selectedNative = new Set<string>()
    if (name === 'OneKeyboard') {
      pending.push(...keyboardFiles.filter((file) => file.endsWith('.swift')))
      for (const file of keyboardNative) {
        if (file.endsWith('.h')) selectedHeaders.add(file)
        if (/\.mm?$/.test(file)) selectedNative.add(file)
      }
    }
    let failure = ''
    while (pending.length) {
      const file = pending.pop()
      if (!file) throw new Error('One implementation source missing: ' + name)
      if (selected.has(file)) continue
      selected.add(file)
      const family = relative(ios, file).split('/')[0]
      if (
        family !== '..' &&
        family !== 'Nitro' &&
        family !== 'SDK' &&
        family !== 'Generated' &&
        family !== basename(file)
      ) {
        const directory = join(ios, family)
        for (const dependency of files)
          if (dependency.startsWith(directory + '/')) pending.push(dependency)
        for (const name of readdirSync(directory, {
          recursive: true,
          encoding: 'utf8',
        })) {
          if (!name.endsWith('.m')) continue
          const native = join(directory, name)
          const header = join(dirname(native), basename(native, '.m') + '.h')
          if (
            existsSync(header) &&
            /@interface\s+\w+\s*\(/.test(readFileSync(header, 'utf8'))
          ) {
            selectedNative.add(native)
            selectedHeaders.add(header)
          }
        }
      }
      const source = activeSwift(contents.get(file)!, isMacOS)
      for (const [, module] of source.matchAll(/^import\s+(\w+)/gm)) {
        if (module === 'NitroModules' || module === 'React') continue
        if (!hasModule(module)) failure = 'missing Apple host SDK module ' + module
      }
      for (const match of source.matchAll(/\b(?:Hybrid|One|one)[A-Z]\w*/g)) {
        const dependency = declarations.get(match[0])
        if (dependency) pending.push(dependency)
        const header = headers.get(match[0])
        if (!header) continue
        selectedHeaders.add(header)
        for (const [native, text] of nativeImplementations) {
          if (!text.includes('"' + basename(header) + '"')) continue
          if (/<React-RCTAppDelegate\//.test(text))
            failure = 'requires the React Native host SDK (' + basename(native) + ')'
          selectedNative.add(native)
        }
      }
    }
    if (failure) {
      unavailable.set(name, failure)
      continue
    }
    const symbols = [...selected].flatMap((file) =>
      [...contents.get(file)!.matchAll(/\bclass\s+(One\w+)/g)].map((match) => match[1]),
    )
    for (const [file, text] of nativeImplementations) {
      if (
        (/\+\s*\(void\)\s*load/.test(text) || /\bRCT_EXPORT_MODULE\s*\(/.test(text)) &&
        symbols.some((symbol) => new RegExp('\\b' + symbol + '\\b').test(text))
      )
        selectedNative.add(file)
    }
    available.push(name)
    serviceSources.set(name, { swift: [...selected], native: [...selectedNative] })
    for (const file of selected) swiftSources.add(file)
    for (const file of selectedNative) sources.add(file)
    for (const file of selectedHeaders) bridgeHeaders.add(file)
  }
  if (react) {
    const definitions = new Map<string, string>()
    for (const name of readdirSync(react.root).filter((name) => /\.mm?$/.test(name))) {
      const file = join(react.root, name)
      const source = readFileSync(file, 'utf8')
      for (const match of source.matchAll(/@implementation\s+(RCT\w+)(?:\s*\((\w+)\))?/g))
        if (!match[2]) definitions.set(match[1], file)
      for (const match of source.matchAll(
        /^[ \t]*(?:[A-Za-z_][\w:*<>]*[ \t]+|\*[ \t]*)+(RCT\w+)[ \t]*\([^;{}]*\)\s*\{/gm,
      ))
        definitions.set(match[1], file)
    }
    const visited = new Set(react.linked)
    const pending = new Set([...sources, ...swiftSources])
    for (const file of pending) {
      if (visited.has(file)) continue
      visited.add(file)
      const references = readFileSync(file, 'utf8').replace(
        /^[ \t]*(?:#|\/\/)[^\n]*$/gm,
        '',
      )
      for (const match of references.matchAll(/\bRCT\w+/g)) {
        const dependency = definitions.get(match[0])
        if (dependency && !visited.has(dependency)) {
          sources.add(dependency)
          pending.add(dependency)
        }
      }
    }
  }
  const frameworks = new Set<string>()
  for (const file of swiftSources)
    for (const match of (contents.get(file) ?? readFileSync(file, 'utf8')).matchAll(
      /^import\s+(\w+)/gm,
    )) {
      frameworks.add(match[1]!)
    }
  return {
    available,
    unavailable,
    serviceSources,
    swiftSources: [...swiftSources].sort(),
    sources: [...sources].sort(),
    bridgeHeaders,
    frameworks,
  }
}

export function nativeSQLiteLinkFlags(files: Iterable<string>) {
  for (const file of files) {
    if (/#include\s*<sqlite3\.h>/.test(readFileSync(file, 'utf8'))) return ['-lsqlite3']
  }
  return []
}

export function oneCppServiceInputs(
  sourcesRoot: { apple: string; cpp: string },
  names: string[],
) {
  const ios = join(sourcesRoot.apple, 'ios')
  const directories = [...new Set([sourcesRoot.cpp, join(sourcesRoot.apple, 'cpp')])]
  const visited = new Set<string>()
  const sources: string[] = []
  function collect(source: string) {
    if (visited.has(source)) return
    visited.add(source)
    if (source.endsWith('.cpp')) sources.push(source)
    for (const match of readFileSync(source, 'utf8').matchAll(/#include\s+"([^"]+)"/g)) {
      const header = [dirname(source), ...directories]
        .map((directory) => join(directory, match[1]))
        .find(existsSync)
      if (!header) continue
      collect(header)
      const implementation = header.replace(/\.(hpp|h)$/, '.cpp')
      if (implementation !== header && existsSync(implementation)) collect(implementation)
    }
  }
  for (const name of names) collect(join(sourcesRoot.cpp, 'Hybrid' + name + '.cpp'))
  const headers = [...visited].filter((file) => /\.(h|hpp)$/.test(file))
  const swiftSources: string[] = []
  for (const name of readdirSync(ios)) {
    if (!/\.mm?$/.test(name)) continue
    const path = join(ios, name)
    const text = readFileSync(path, 'utf8')
    if (headers.some((header) => text.includes('"' + basename(header) + '"'))) {
      sources.push(path)
      const swift = path.replace(/\.mm?$/, '.swift')
      if (existsSync(swift)) swiftSources.push(swift)
    }
  }
  return { sources, headers, swiftSources, linkFlags: nativeSQLiteLinkFlags(visited) }
}

export function linkOneNitroInput(source: string, target: string) {
  const existing = lstatSync(target, { throwIfNoEntry: false })
  if (existing?.isSymbolicLink() && readlinkSync(target) === source) return
  if (existing) rmSync(target, { recursive: true })
  symlinkSync(source, target)
}

export function generateOneNitroBindings(options: {
  dependencyRoot: string
  nitrogenPackage: string
  input: string
  generated: string
  platform: string
  apple: string
  moduleName: string
  registrations: ReadonlyMap<string, { language: 'swift' | 'c++'; className: string }>
}) {
  const {
    dependencyRoot,
    nitrogenPackage,
    input,
    generated,
    platform,
    apple,
    moduleName,
    registrations,
  } = options
  const config = {
    cxxNamespace: ['one'],
    ios: { iosModuleName: moduleName },
    android: { androidNamespace: ['one'], androidCxxLibName: moduleName },
    autolinking: Object.fromEntries(
      [...registrations].map(([name, { language, className }]) => [
        name,
        { ios: { language, implementationClassName: className } },
      ]),
    ),
  }
  const specsByName = new Map(
    readOneServiceSpecs(platform, apple).map(({ name, spec }) => [name, spec]),
  )
  const selected = [...registrations.keys()].map((name) => {
    const spec = specsByName.get(name)
    if (!spec) throw new Error('no Apple Nitro implementation for ' + name)
    return spec
  })
  const generator = join(dirname(nitrogenPackage), 'lib/index.js')
  const hash = createHash('sha256').update(JSON.stringify(config))
  const dependencies = oneSpecFiles(selected)
  for (const source of dependencies) hash.update(source).update(readFileSync(source))
  hash.update(readFileSync(nitrogenPackage))
  const identity = hash.digest('hex')
  const receipt = join(input, 'generated.inputs')
  const initializer = join(generated, 'ios', moduleName + 'Autolinking.mm')
  if (
    existsSync(initializer) &&
    existsSync(receipt) &&
    readFileSync(receipt, 'utf8') === identity
  )
    return

  const specs = join(input, 'platform/specs')
  rmSync(specs, { recursive: true, force: true })
  rmSync(generated, { recursive: true, force: true })
  mkdirSync(specs, { recursive: true })
  linkOneNitroInput(join(dependencyRoot, 'node_modules'), join(input, 'node_modules'))
  for (const entry of readdirSync(platform, { withFileTypes: true }))
    if (entry.isDirectory() && entry.name !== 'specs')
      linkOneNitroInput(join(platform, entry.name), join(input, 'platform', entry.name))
  for (const source of dependencies)
    if (dirname(source) === join(platform, 'specs'))
      copyFileSync(source, join(specs, basename(source)))
  writeFileSync(join(input, 'nitro.json'), JSON.stringify(config))
  const result = spawnSync('node', [generator, specs, '--out', generated], {
    cwd: input,
    encoding: 'utf8',
    windowsHide: true,
  })
  if (result.status !== 0) throw new Error(result.stderr || result.stdout)
  if (!existsSync(initializer))
    throw new Error('Nitrogen did not generate the selected native services')
  writeFileSync(receipt, identity)
}
