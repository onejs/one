import { execFileSync } from 'node:child_process'
import { existsSync, readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { join } from 'node:path'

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
    { cwd: projectRoot, stdio: 'inherit', windowsHide: true },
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
      ? ['-Xfrontend', '-import-module', '-Xfrontend', 'OneSwiftPackages']
      : []),
    '-Xcc',
    '-I' + join(services.directory, 'node_modules/one/ios'),
  ]
}
