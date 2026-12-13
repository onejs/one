import { execFileSync } from 'node:child_process'
import { existsSync, readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { basename, isAbsolute, join, relative, resolve } from 'node:path'
import type { AppleSDK } from '../apple/link'

export function appPackageInputs(path: string | undefined) {
  const deferredSwiftPackages = new Map<string, string[]>()
  if (!path)
    return {
      swiftFlags: [],
      linkFlags: [],
      inputs: [],
      resources: [],
      deferredSwiftPackages,
    }
  const value: unknown = JSON.parse(readFileSync(path, 'utf8'))
  if (!value || typeof value !== 'object' || Array.isArray(value))
    throw new Error('PEACH_HOST_PACKAGES requires a JSON object')
  function strings(list: unknown, field: string): string[] {
    if (
      !Array.isArray(list) ||
      !list.every((entry): entry is string => typeof entry === 'string')
    )
      throw new Error('PEACH_HOST_PACKAGES requires a string array at ' + field)
    return list
  }
  const linkFlags = strings(Reflect.get(value, 'linkFlags'), 'linkFlags')
  const deferred: unknown = Reflect.get(value, 'deferredSwiftPackages')
  if (deferred !== undefined) {
    if (!deferred || typeof deferred !== 'object' || Array.isArray(deferred))
      throw new Error('PEACH_HOST_PACKAGES deferredSwiftPackages requires a JSON object')
    for (const [name, input] of Object.entries(deferred)) {
      if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(name))
        throw new Error('invalid deferred Swift package ' + name)
      const flags = strings(input, 'deferredSwiftPackages.' + name)
      if (flags.some((flag) => !linkFlags.includes(flag)))
        throw new Error(
          'deferred Swift package ' + name + ' requires inputs listed in linkFlags',
        )
      deferredSwiftPackages.set(name, flags)
    }
  }
  return {
    swiftFlags: strings(Reflect.get(value, 'swiftFlags'), 'swiftFlags'),
    linkFlags,
    inputs: [path, ...strings(Reflect.get(value, 'inputs'), 'inputs')],
    resources: strings(Reflect.get(value, 'resources'), 'resources'),
    deferredSwiftPackages,
  }
}

// the prebuilt binaries a package declares at one.apple in its package.json
export function applePackageInputs(roots: readonly string[], sdk: AppleSDK) {
  const linkFlags: string[] = []
  const frameworks: string[] = []
  const resources: string[] = []
  for (const root of roots) {
    const value: unknown = JSON.parse(readFileSync(join(root, 'package.json'), 'utf8'))
    if (!value || typeof value !== 'object') continue
    const one: unknown = Reflect.get(value, 'one')
    const apple: unknown =
      one && typeof one === 'object' ? Reflect.get(one, 'apple') : undefined
    if (apple === undefined) continue
    const name = String(Reflect.get(value, 'name') ?? root)
    if (!apple || typeof apple !== 'object' || Array.isArray(apple))
      throw new Error(name + ' requires a JSON object at one.apple')
    for (const field of Object.keys(apple))
      if (!['staticLibraries', 'frameworks', 'resources'].includes(field))
        throw new Error(name + ' declares an unknown one.apple field ' + field)
    const packageFiles = (field: string) => {
      const list: unknown = Reflect.get(apple, field) ?? []
      if (
        !Array.isArray(list) ||
        !list.every((entry): entry is string => typeof entry === 'string')
      )
        throw new Error(name + ' requires a string array at one.apple.' + field)
      return list.map((path) => {
        const file = resolve(root, path)
        const fromRoot = relative(root, file)
        if (
          isAbsolute(path) ||
          !fromRoot ||
          fromRoot === '..' ||
          fromRoot.startsWith('../')
        )
          throw new Error(
            `${name} one.apple.${field} paths must be inside the package: ${path}`,
          )
        if (!existsSync(file)) throw new Error(`${name} is missing ${path}`)
        return file
      })
    }
    for (const xcframework of packageFiles('staticLibraries')) {
      const library = xcframeworkSlice(xcframework, sdk, name)
      // a static framework's archive is its binary
      linkFlags.push(
        '-Wl,-force_load,' +
          (library.endsWith('.framework')
            ? join(library, basename(library, '.framework'))
            : library),
      )
    }
    for (const xcframework of packageFiles('frameworks')) {
      const framework = xcframeworkSlice(xcframework, sdk, name)
      if (!framework.endsWith('.framework'))
        throw new Error(
          `${name} one.apple.frameworks lists a non-framework library ${xcframework}`,
        )
      // the app's Frameworks folder holds one framework of each name
      if (frameworks.some((other) => basename(other) === basename(framework)))
        throw new Error(`${name} embeds a second ${basename(framework)}`)
      frameworks.push(framework)
    }
    resources.push(...packageFiles('resources'))
  }
  return { linkFlags, frameworks, resources }
}

// the arm64 library an xcframework carries for the sdk
function xcframeworkSlice(xcframework: string, sdk: AppleSDK, name: string) {
  const info: unknown = JSON.parse(
    // runner-toolchain-platform: darwin
    execFileSync(
      'plutil',
      ['-convert', 'json', '-o', '-', join(xcframework, 'Info.plist')],
      { encoding: 'utf8' },
    ),
  )
  const libraries: unknown =
    info && typeof info === 'object' ? Reflect.get(info, 'AvailableLibraries') : undefined
  if (!Array.isArray(libraries)) throw new Error('invalid XCFramework ' + xcframework)
  const platform = sdk === 'macosx' ? 'macos' : 'ios'
  const variant = sdk === 'iphonesimulator' ? 'simulator' : undefined
  const library = libraries.find((entry: unknown): entry is object => {
    if (!entry || typeof entry !== 'object') return false
    const architectures: unknown = Reflect.get(entry, 'SupportedArchitectures')
    return (
      Reflect.get(entry, 'SupportedPlatform') === platform &&
      Reflect.get(entry, 'SupportedPlatformVariant') === variant &&
      Array.isArray(architectures) &&
      architectures.includes('arm64')
    )
  })
  const identifier: unknown = library && Reflect.get(library, 'LibraryIdentifier')
  const path: unknown = library && Reflect.get(library, 'LibraryPath')
  if (typeof identifier !== 'string' || typeof path !== 'string')
    throw new Error(`${name} ${basename(xcframework)} has no arm64 ${sdk} library`)
  return join(xcframework, identifier, path)
}

export function iosAppFonts(projectRoot: string, output: string): string[] {
  const manifest = join(projectRoot, 'package.json')
  if (!existsSync(manifest)) return []
  const require = createRequire(manifest)
  const { dependencies, devDependencies } = require('./package.json')
  if (!dependencies?.expo && !devDependencies?.expo) return []
  const result = join(output, 'ios-app-fonts.json')
  // expo's dynamic config uses the project's node module loader.
  execFileSync(
    'node',
    [
      '--input-type=module',
      '-e',
      `import { writeFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { dirname, join } from 'node:path'
const root = process.cwd()
const require = createRequire(join(root, 'package.json'))
const expo = createRequire(require.resolve('expo/package.json'))
const { getConfig } = expo('@expo/config')
const { exp } = getConfig(root, { skipSDKVersionRequirement: true })
const declaration = exp.plugins?.find((plugin) => Array.isArray(plugin) && plugin[0] === 'expo-font')
const { fonts = [], ios } = declaration?.[1] ?? {}
const paths = [...fonts, ...(ios?.fonts ?? [])]
const resolved = paths.length
  ? await require(join(dirname(require.resolve('expo-font/plugin')), 'utils.js')).resolveFontPaths(paths, root)
  : []
writeFileSync(process.argv[1], JSON.stringify([...new Set(resolved)]))
`,
      result,
    ],
    { cwd: projectRoot, stdio: 'inherit' },
  )
  const files: unknown = JSON.parse(readFileSync(result, 'utf8'))
  if (
    !Array.isArray(files) ||
    !files.every((path): path is string => typeof path === 'string')
  )
    throw new Error('invalid iOS app font paths')
  return files
}

export function appSwiftCompileFlags(
  services: { directory: string; swiftFlags: readonly string[] },
  appPackages: { swiftFlags: readonly string[] },
  swiftPackages: boolean,
) {
  return [
    ...services.swiftFlags,
    ...appPackages.swiftFlags,
    ...(swiftPackages
      ? ['-Xfrontend', '-import-module', '-Xfrontend', 'PeachOneControls']
      : []),
    '-Xcc',
    '-I' + join(services.directory, 'node_modules/one/ios'),
  ]
}
