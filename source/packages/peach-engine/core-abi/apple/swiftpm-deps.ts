import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  realpathSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { tmpdir } from 'node:os'
import { basename, dirname, extname, join, resolve } from 'node:path'
import { hashTree, storedModule } from '../build/store'

export interface SwiftPMRemoteRequirement {
  kind: 'exact' | 'range' | 'branch' | 'revision'
  value: string
  upperBound?: string
}

export type SwiftPMDependency =
  | {
      kind: 'remote'
      identity: string
      url: string
      requirement: SwiftPMRemoteRequirement
      owner: string
    }
  | {
      kind: 'local'
      identity: string
      path: string
      owner: string
    }

export type SwiftPMTargetDep =
  | { kind: 'product'; name: string; package: string }
  | { kind: 'byName'; name: string }

export interface SwiftPMModule {
  owner: string
  dependencies: SwiftPMDependency[]
  targetDeps: SwiftPMTargetDep[]
  manifestText: string
}

export interface SwiftPMPlan {
  modules: SwiftPMModule[]
  dependencies: SwiftPMDependency[]
  targetDeps: SwiftPMTargetDep[]
  linkerFlags: string[]
  minIOS: string | undefined
  minMacOS: string | undefined
  manifestText: string
  cacheSignature: string
}

export interface SwiftPMBuildResult {
  swiftFlags: string[]
  linkFlags: string[]
  headers: string[]
  objects: string[]
  frameworks: string[]
  resources: string[]
}

function asRecord(value: unknown): Record<string, unknown> | undefined {
  return value && typeof value === 'object' && !Array.isArray(value)
    ? Object.fromEntries(Object.entries(value))
    : undefined
}

function asArray(value: unknown): unknown[] {
  return Array.isArray(value) ? value : []
}

function asString(value: unknown): string | undefined {
  return typeof value === 'string' ? value : undefined
}

function compareVersions(a: string, b: string) {
  const pa = a.split('.').map(Number)
  const pb = b.split('.').map(Number)
  const len = Math.max(pa.length, pb.length)
  for (let i = 0; i < len; i++) {
    const diff = (pa[i] ?? 0) - (pb[i] ?? 0)
    if (diff !== 0) return diff
  }
  return 0
}

function maxVersion(a: string | undefined, b: string | undefined) {
  if (!a) return b
  if (!b) return a
  return compareVersions(a, b) >= 0 ? a : b
}

function parseRequirement(
  raw: Record<string, unknown> | undefined,
  owner: string,
  identity: string,
): SwiftPMRemoteRequirement {
  if (!raw) throw new Error(`${owner}: missing requirement for Swift package ${identity}`)
  const exact = asString(asArray(raw.exact)[0])
  if (exact) return { kind: 'exact', value: exact }
  const branch = asString(asArray(raw.branch)[0])
  if (branch) return { kind: 'branch', value: branch }
  const revision = asString(asArray(raw.revision)[0])
  if (revision) return { kind: 'revision', value: revision }
  const range = asRecord(asArray(raw.range)[0])
  const lower = asString(range?.lowerBound)
  const upper = asString(range?.upperBound)
  if (lower && upper) return { kind: 'range', value: lower, upperBound: upper }
  throw new Error(
    `${owner}: unsupported SwiftPM version requirement for ${identity}: ${JSON.stringify(raw)}`,
  )
}

function normalizeRemoteUrl(url: string) {
  return url
    .trim()
    .replace(/\/+$/, '')
    .replace(/\.git$/i, '')
}

function formatRequirement(req: SwiftPMRemoteRequirement) {
  switch (req.kind) {
    case 'exact':
      return `exact: ${JSON.stringify(req.value)}`
    case 'branch':
      return `branch: ${JSON.stringify(req.value)}`
    case 'revision':
      return `revision: ${JSON.stringify(req.value)}`
    case 'range':
      return `${JSON.stringify(req.value)}..<${JSON.stringify(req.upperBound ?? '')}`
  }
}

function formatPlatformVersion(platform: 'ios' | 'macos', version: string) {
  const parts = version.split('.').map((p) => Number(p) || 0)
  const major = parts[0] ?? (platform === 'ios' ? 17 : 14)
  const minor = parts[1] ?? 0
  if (minor === 0) {
    return platform === 'ios' ? `.iOS(.v${major})` : `.macOS(.v${major})`
  }
  return platform === 'ios' ? `.iOS("${major}.${minor}")` : `.macOS("${major}.${minor}")`
}

function conditionMatchesPlatform(
  condition: Record<string, unknown> | undefined,
  platform: 'ios' | 'macos',
) {
  if (!condition) return true
  const platforms = asArray(condition.platformNames)
    .map(asString)
    .filter((entry): entry is string => entry !== undefined)
  if (platforms.length && !platforms.includes(platform)) return false
  return true
}

function dumpPackageManifest(packageDir: string): Record<string, unknown> {
  // runner-toolchain-platform: darwin
  const output = execFileSync(
    'env',
    [
      '-u',
      'SDKROOT',
      'xcrun',
      'swift',
      'package',
      '--package-path',
      packageDir,
      'dump-package',
    ],
    { encoding: 'utf8', windowsHide: true },
  )
  const parsed = asRecord(JSON.parse(output))
  if (!parsed)
    throw new Error(`${packageDir}: swift package dump-package returned invalid JSON`)
  return parsed
}

export function planSwiftPMDependencies(
  swiftPackages: readonly string[],
  platform: 'ios' | 'macos',
): SwiftPMPlan | undefined {
  const candidates = swiftPackages.filter((dir) => {
    const manifest = join(dir, 'Package.swift')
    if (!existsSync(manifest)) return false
    const text = readFileSync(manifest, 'utf8')
    return /\.package\s*\(/.test(text) || /\.binaryTarget\s*\(/.test(text)
  })
  if (!candidates.length) return undefined

  const modules: SwiftPMModule[] = []
  const allDependencies: SwiftPMDependency[] = []
  const allTargetDeps: SwiftPMTargetDep[] = []
  const linkerFlags: string[] = []
  let minIOS: string | undefined
  let minMacOS: string | undefined

  for (const dir of candidates) {
    const dump = dumpPackageManifest(dir)
    for (const rawPlatform of asArray(dump.platforms)) {
      const entry = asRecord(rawPlatform)
      const name = asString(entry?.platformName)
      const version = asString(entry?.version)
      if (name === 'ios' && version) minIOS = maxVersion(minIOS, version)
      if (name === 'macos' && version) minMacOS = maxVersion(minMacOS, version)
    }

    const depByIdentity = new Map<string, SwiftPMDependency>()
    const targetDepByKey = new Map<string, SwiftPMTargetDep>()
    for (const rawDep of asArray(dump.dependencies)) {
      const dep = asRecord(rawDep)
      if (!dep) continue
      const sc = asRecord(asArray(dep.sourceControl)[0])
      if (sc) {
        const identity = asString(sc.identity)?.toLowerCase()
        const location = asRecord(sc.location)
        const remote = asRecord(asArray(location?.remote)[0])
        const localUrl = asString(asArray(location?.local)[0])
        const rawUrl =
          asString(remote?.urlString) ?? (localUrl ? `file://${localUrl}` : undefined)
        if (!identity || !rawUrl)
          throw new Error(
            `${dir}: could not read sourceControl dependency from Package.swift`,
          )
        const url = normalizeRemoteUrl(rawUrl)
        const requirement = parseRequirement(asRecord(sc.requirement), dir, identity)
        depByIdentity.set(identity, {
          kind: 'remote',
          identity,
          url,
          requirement,
          owner: dir,
        })
        continue
      }
      const fsDep = asRecord(asArray(dep.fileSystem)[0])
      if (fsDep) {
        const identity = asString(fsDep.identity)?.toLowerCase()
        const rawPath = asString(fsDep.path)
        if (!identity || !rawPath)
          throw new Error(
            `${dir}: could not read local SwiftPM dependency from Package.swift`,
          )
        const candidate = resolve(dir, rawPath)
        const resolved = existsSync(candidate) ? realpathSync(candidate) : candidate
        depByIdentity.set(identity, {
          kind: 'local',
          identity,
          path: resolved,
          owner: dir,
        })
      }
    }

    const targets = asArray(dump.targets)
      .map(asRecord)
      .filter((t): t is Record<string, unknown> => !!t)
    const ownTargetNames = new Set(
      targets.map((t) => asString(t.name)).filter((n): n is string => !!n),
    )

    for (const target of targets) {
      const type = asString(target.type)
      if (type === 'test') continue
      if (type === 'macro' || type === 'plugin') {
        throw new Error(
          `${dir}: SwiftPM ${type} target ${asString(target.name) ?? ''} is not supported in One Swift packages yet`,
        )
      }
      if (type === 'binary') {
        throw new Error(
          `${dir}: declare binary target ${asString(target.name) ?? ''} inside a dependency Package.swift referenced via .package(path:) or .package(url:)`,
        )
      }
      for (const rawTargetDep of asArray(target.dependencies)) {
        const td = asRecord(rawTargetDep)
        if (!td) continue
        const product = asArray(td.product)
        if (product.length) {
          const name = asString(product[0])
          const pkg = asString(product[1])
          const condition = asRecord(product[3])
          if (!conditionMatchesPlatform(condition, platform)) continue
          if (name && pkg) {
            const key = `product:${pkg.toLowerCase()}:${name}`
            targetDepByKey.set(key, { kind: 'product', name, package: pkg })
          }
          continue
        }
        const byName = asArray(td.byName)
        if (byName.length) {
          const name = asString(byName[0])
          const condition = asRecord(byName[1])
          if (!conditionMatchesPlatform(condition, platform)) continue
          if (name && !ownTargetNames.has(name)) {
            targetDepByKey.set(`byName:${name}`, { kind: 'byName', name })
          }
        }
      }
      for (const rawSetting of asArray(target.settings)) {
        const setting = asRecord(rawSetting)
        if (!setting || asString(setting.tool) !== 'linker') continue
        if (!conditionMatchesPlatform(asRecord(setting.condition), platform)) continue
        const kind = asRecord(setting.kind)
        if (!kind) continue
        const fw = asString(asRecord(kind.linkedFramework)?._0)
        if (fw) linkerFlags.push('-framework', fw)
        const lib = asString(asRecord(kind.linkedLibrary)?._0)
        if (lib) linkerFlags.push('-l' + lib)
      }
    }

    const modDeps = [...depByIdentity.values()].sort((a, b) =>
      a.identity.localeCompare(b.identity),
    )
    const modTargetDeps = [...targetDepByKey.entries()]
      .sort(([a], [b]) => a.localeCompare(b))
      .map(([, dep]) => dep)
    if (!modDeps.length || !modTargetDeps.length) continue
    allDependencies.push(...modDeps)
    allTargetDeps.push(...modTargetDeps)
    modules.push({
      owner: dir,
      dependencies: modDeps,
      targetDeps: modTargetDeps,
      manifestText: '',
    })
  }

  if (!modules.length) return undefined

  const platformsClause = `[${formatPlatformVersion('ios', maxVersion('17.0', minIOS) ?? '17.0')}, ${formatPlatformVersion('macos', maxVersion('14.0', minMacOS) ?? '14.0')}]`
  const renderPackage = (
    name: string,
    deps: readonly SwiftPMDependency[],
    targetDeps: readonly SwiftPMTargetDep[],
  ) => {
    const depLines = deps.map((dep) =>
      dep.kind === 'remote'
        ? `    .package(url: ${JSON.stringify(dep.url)}, ${formatRequirement(dep.requirement)}),`
        : `    .package(path: ${JSON.stringify(dep.path)}),`,
    )
    const targetDepLines = targetDeps.map((dep) =>
      dep.kind === 'product'
        ? `        .product(name: ${JSON.stringify(dep.name)}, package: ${JSON.stringify(dep.package)}),`
        : `        ${JSON.stringify(dep.name)},`,
    )
    return `// swift-tools-version: 6.0
import PackageDescription

let package = Package(
  name: ${JSON.stringify(name)},
  platforms: ${platformsClause},
  products: [
    .library(name: ${JSON.stringify(name)}, targets: [${JSON.stringify(name)}]),
  ],
  dependencies: [
${depLines.join('\n')}
  ],
  targets: [
    .target(
      name: ${JSON.stringify(name)},
      dependencies: [
${targetDepLines.join('\n')}
      ],
      path: "Sources/${name}"
    ),
  ]
)
`
  }

  let manifestText: string
  if (modules.length === 1) {
    const only = modules[0]!
    manifestText = renderPackage('OneSwiftPMDeps', only.dependencies, only.targetDeps)
    only.manifestText = manifestText
  } else {
    const proxyDeps: string[] = []
    const proxyTargetDeps: string[] = []
    modules.forEach((mod, index) => {
      const proxyName = `OneSwiftPMProxy${index}`
      mod.manifestText = renderPackage(proxyName, mod.dependencies, mod.targetDeps)
      proxyDeps.push(`    .package(path: "proxies/m${index}"),`)
      proxyTargetDeps.push(
        `        .product(name: ${JSON.stringify(proxyName)}, package: "m${index}"),`,
      )
    })
    manifestText = `// swift-tools-version: 6.0
import PackageDescription

let package = Package(
  name: "OneSwiftPMDeps",
  platforms: ${platformsClause},
  products: [
    .library(name: "OneSwiftPMDeps", targets: ["OneSwiftPMDeps"]),
  ],
  dependencies: [
${proxyDeps.join('\n')}
  ],
  targets: [
    .target(
      name: "OneSwiftPMDeps",
      dependencies: [
${proxyTargetDeps.join('\n')}
      ],
      path: "Sources/OneSwiftPMDeps"
    ),
  ]
)
`
  }

  const cacheSignature = [manifestText, ...modules.map((m) => m.manifestText)].join(
    '\0---\0',
  )
  return {
    modules,
    dependencies: allDependencies,
    targetDeps: allTargetDeps,
    linkerFlags,
    minIOS,
    minMacOS,
    manifestText,
    cacheSignature,
  }
}

function writeWrapperPackage(dir: string, plan: SwiftPMPlan) {
  const sources = join(dir, 'Sources/OneSwiftPMDeps')
  mkdirSync(sources, { recursive: true })
  writeFileSync(join(dir, 'Package.swift'), plan.manifestText)
  writeFileSync(join(sources, 'Stub.swift'), 'public enum _OneSwiftPMDeps {}\n')
  if (plan.modules.length > 1) {
    plan.modules.forEach((mod, index) => {
      const proxyName = `OneSwiftPMProxy${index}`
      const proxyDir = join(dir, 'proxies', `m${index}`)
      const proxySources = join(proxyDir, 'Sources', proxyName)
      mkdirSync(proxySources, { recursive: true })
      writeFileSync(join(proxyDir, 'Package.swift'), mod.manifestText)
      writeFileSync(join(proxySources, 'Stub.swift'), `public enum _${proxyName} {}\n`)
    })
  }
}

type ParsedLock = {
  root: Record<string, unknown>
  pins: Record<string, unknown>[]
  version: number | undefined
}

function parseLock(lockText: string): ParsedLock | null {
  try {
    const root = asRecord(JSON.parse(lockText))
    if (!root) return null
    const container = Array.isArray(root.pins) ? root : asRecord(root.object)
    const rawPins = asArray(container?.pins)
    const pins = rawPins
      .map(asRecord)
      .filter((pin): pin is Record<string, unknown> => pin !== null)
    const version = typeof root.version === 'number' ? root.version : undefined
    return { root, pins, version }
  } catch {
    return null
  }
}

function pinIdentity(pin: Record<string, unknown>): string | undefined {
  return asString(pin.identity ?? pin.package)?.toLowerCase()
}

function lockCoversIdentities(lockText: string, identities: readonly string[]): boolean {
  const parsed = parseLock(lockText)
  if (!parsed) return false
  const present = new Set(
    parsed.pins.map(pinIdentity).filter((id): id is string => Boolean(id)),
  )
  return identities.every((id) => present.has(id))
}

// preserve pins for other platforms (e.g. macOS vs iOS) when rewriting appRoot/Package.resolved
export function mergeSwiftPMLocks(previousLock: string, nextLock: string): string {
  if (!previousLock || !nextLock) return nextLock
  const prev = parseLock(previousLock)
  const next = parseLock(nextLock)
  if (!prev || !next || prev.version !== next.version) return nextLock
  const container = Array.isArray(next.root.pins) ? next.root : asRecord(next.root.object)
  if (!container) return nextLock
  const seen = new Set(
    next.pins.map(pinIdentity).filter((id): id is string => Boolean(id)),
  )
  const merged = [...next.pins]
  for (const pin of prev.pins) {
    const id = pinIdentity(pin)
    if (id && !seen.has(id)) {
      seen.add(id)
      merged.push(pin)
    }
  }
  merged.sort((a, b) => (pinIdentity(a) ?? '').localeCompare(pinIdentity(b) ?? ''))
  container.pins = merged
  return JSON.stringify(next.root, null, 2) + '\n'
}

// canonicalize all pins (including transitive leaves) so any lock revision update invalidates cache
export function lockSignature(lockText: string): string {
  const parsed = parseLock(lockText)
  if (!parsed) return lockText
  const sorted = [...parsed.pins].sort((a, b) =>
    (pinIdentity(a) ?? '').localeCompare(pinIdentity(b) ?? ''),
  )
  return JSON.stringify(sorted)
}

function resolveSwiftPMLock(plan: SwiftPMPlan, seedLockPath: string): string {
  const resolveDir = mkdtempSync(join(tmpdir(), 'one-swiftpm-resolve-'))
  try {
    writeWrapperPackage(resolveDir, plan)
    const lockInWork = join(resolveDir, 'Package.resolved')
    if (existsSync(seedLockPath)) copyFileSync(seedLockPath, lockInWork)
    // runner-toolchain-platform: darwin
    execFileSync(
      'env',
      [
        '-u',
        'SDKROOT',
        'xcrun',
        'swift',
        'package',
        '--disable-keychain',
        '--package-path',
        resolveDir,
        'resolve',
      ],
      { stdio: 'inherit', windowsHide: true },
    )
    return existsSync(lockInWork) ? readFileSync(lockInWork, 'utf8') : ''
  } finally {
    rmSync(resolveDir, { recursive: true, force: true })
  }
}

function collectGeneratedModuleMaps(
  buildDir: string,
  swiftModules: ReadonlySet<string>,
): string[] {
  const intermediates = join(buildDir, 'out/Intermediates.noindex')
  if (!existsSync(intermediates)) return []
  const maps: string[] = []
  for (const entry of readdirSync(intermediates, { withFileTypes: true })) {
    if (!entry.isDirectory() || !entry.name.startsWith('GeneratedModuleMaps')) continue
    const dir = join(intermediates, entry.name)
    for (const file of readdirSync(dir).sort()) {
      if (!file.endsWith('.modulemap')) continue
      const moduleName = basename(file, '.modulemap')
      if (
        moduleName === 'OneSwiftPMDeps' ||
        moduleName.startsWith('OneSwiftPMProxy') ||
        swiftModules.has(moduleName)
      )
        continue
      maps.push(join(dir, file))
    }
  }
  return maps.sort()
}

export async function buildAppleSwiftPMDependencies({
  appRoot,
  swiftPackages,
  platform,
  sdkPath,
  target,
  jobs,
}: {
  appRoot: string
  swiftPackages: readonly string[]
  platform: 'ios' | 'macos'
  sdkPath: string
  target: string
  jobs: number
}): Promise<SwiftPMBuildResult | undefined> {
  const plan = planSwiftPMDependencies(swiftPackages, platform)
  if (!plan) return undefined
  const grant = Number(process.env.TM_EXEC_CPU_CORES)
  if (Number.isSafeInteger(grant) && grant > 0) jobs = Math.min(grant, jobs)

  // reuse appRoot/Package.resolved when it already pins every remote dependency so
  // cached builds stay offline; resolve and write it when missing or incomplete
  const remoteIdentities = [
    ...new Set(
      plan.dependencies.filter((dep) => dep.kind === 'remote').map((dep) => dep.identity),
    ),
  ].sort()
  const appLock = join(appRoot, 'Package.resolved')
  let resolvedLock = ''
  let usedExistingLock = false
  const existingLock =
    remoteIdentities.length && existsSync(appLock) ? readFileSync(appLock, 'utf8') : ''
  if (remoteIdentities.length) {
    if (existingLock && lockCoversIdentities(existingLock, remoteIdentities)) {
      resolvedLock = existingLock
      usedExistingLock = true
    } else {
      const resolved = resolveSwiftPMLock(plan, appLock)
      resolvedLock = mergeSwiftPMLocks(existingLock, resolved)
      if (resolvedLock && resolvedLock !== existingLock) {
        writeFileSync(appLock, resolvedLock)
        console.log(
          `[one] ${existingLock ? 'updated' : 'wrote'} ${appLock} — commit it to pin Swift package versions`,
        )
      }
    }
  }

  // runner-toolchain-platform: darwin
  const swiftVersion = execFileSync('xcrun', ['swiftc', '--version'], {
    encoding: 'utf8',
    windowsHide: true,
  })
  const computeKey = (lockText: string) => {
    const hash = createHash('sha256')
      .update(plan.cacheSignature)
      .update('\0')
      .update(lockSignature(lockText))
      .update('\0')
      .update(target)
      .update('\0')
      .update(readFileSync(join(sdkPath, 'SDKSettings.json')))
      .update('\0')
      .update(swiftVersion.split('\n')[0] ?? swiftVersion)
      .update('\0')
      .update(readFileSync(new URL(import.meta.url)))
    for (const dep of plan.dependencies) {
      if (dep.kind === 'local') {
        hash.update(dep.path).update('\0')
        hashTree(
          hash,
          dep.path,
          (file) => !/(?:^|[\\/])\.(?:build|git|swiftpm)(?:[\\/]|$)/.test(file),
        )
      }
    }
    return hash.digest('hex').slice(0, 24)
  }

  const runBuild = (lockText: string) =>
    storedModule(
      'apple-swiftpm-deps',
      computeKey(lockText),
      ['swiftFlags', 'linkFlags', 'headers', 'objects', 'frameworks', 'resources'],
      async (directory) => {
        const wrapper = join(directory, 'wrapper')
        const scratch = join(directory, 'build')
        writeWrapperPackage(wrapper, plan)
        if (lockText) writeFileSync(join(wrapper, 'Package.resolved'), lockText)
        const swift = [
          '-u',
          'SDKROOT',
          'xcrun',
          'swift',
          'build',
          '--disable-keychain',
          '--package-path',
          wrapper,
          '--scratch-path',
          scratch,
          '--triple',
          target,
          '--sdk',
          sdkPath,
          '--configuration',
          'release',
          ...(lockText ? ['--disable-automatic-resolution'] : []),
        ]
        // runner-toolchain-platform: darwin
        execFileSync(
          'env',
          [...swift, '--target', 'OneSwiftPMDeps', '--jobs', String(jobs)],
          { stdio: 'inherit', windowsHide: true },
        )
        // runner-toolchain-platform: darwin
        const binPath = execFileSync('env', [...swift, '--show-bin-path'], {
          encoding: 'utf8',
          windowsHide: true,
        }).trim()

        const entries = readdirSync(binPath, { withFileTypes: true }).sort((a, b) =>
          a.name < b.name ? -1 : a.name > b.name ? 1 : 0,
        )
        const swiftModules = new Set<string>()
        const headers: string[] = []
        const objects: string[] = []
        const frameworks: string[] = []
        const resources: string[] = []
        const swiftFlags: string[] = ['-I', binPath]
        const linkFlags: string[] = []

        const isWrapperArtifact = (name: string) =>
          name === 'OneSwiftPMDeps' || name.startsWith('OneSwiftPMProxy')

        for (const entry of entries) {
          const full = join(binPath, entry.name)
          if (entry.isDirectory() && entry.name.endsWith('.swiftmodule')) {
            const modName = basename(entry.name, '.swiftmodule')
            if (isWrapperArtifact(modName)) continue
            swiftModules.add(modName)
            for (const sub of readdirSync(full).sort()) {
              if (sub.endsWith('.swiftmodule')) headers.push(join(full, sub))
            }
          } else if (
            entry.isFile() &&
            (extname(entry.name) === '.o' || extname(entry.name) === '.a')
          ) {
            const stem = basename(entry.name, extname(entry.name)).replace(/^lib/, '')
            if (isWrapperArtifact(stem)) continue
            objects.push(full)
          } else if (entry.isDirectory() && entry.name.endsWith('.bundle')) {
            resources.push(full)
          } else if (entry.isDirectory() && entry.name.endsWith('.framework')) {
            frameworks.push(full)
          }
        }

        const packageFrameworksDir = join(binPath, 'PackageFrameworks')
        if (existsSync(packageFrameworksDir)) {
          for (const entry of readdirSync(packageFrameworksDir, {
            withFileTypes: true,
          }).sort((a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : 0))) {
            if (entry.isDirectory() && entry.name.endsWith('.framework')) {
              frameworks.push(join(packageFrameworksDir, entry.name))
            }
          }
        }

        const frameworkDirs = [...new Set(frameworks.map((fw) => dirname(fw)))].sort()
        for (const fwDir of frameworkDirs) {
          swiftFlags.push('-F', fwDir)
          linkFlags.push('-F', fwDir)
        }
        for (const fw of frameworks) {
          linkFlags.push('-framework', basename(fw, '.framework'))
        }

        const moduleMaps = collectGeneratedModuleMaps(scratch, swiftModules)
        for (const map of moduleMaps) {
          swiftFlags.push('-Xcc', `-fmodule-map-file=${map}`)
          headers.push(map)
        }

        return { swiftFlags, linkFlags, headers, objects, frameworks, resources }
      },
    )

  let built: SwiftPMBuildResult
  try {
    built = await runBuild(resolvedLock)
  } catch (error) {
    // if an existing Package.resolved no longer satisfies bumped manifest requirements,
    // re-resolve, update Package.resolved, and build once with the refreshed pins
    if (!usedExistingLock || !remoteIdentities.length) throw error
    const refreshed = mergeSwiftPMLocks(existingLock, resolveSwiftPMLock(plan, appLock))
    if (!refreshed || refreshed === resolvedLock) throw error
    writeFileSync(appLock, refreshed)
    console.log(`[one] updated ${appLock} — commit it to pin Swift package versions`)
    built = await runBuild(refreshed)
  }
  return {
    ...built,
    linkFlags: [...built.linkFlags, ...plan.linkerFlags],
  }
}

// on macOS each app Swift package is its own dylib; linking shared SwiftPM objects into one
// shared dylib prevents duplicate Swift type metadata when two packages use the same library
export function buildMacSwiftPMDepsDylib({
  output,
  sdk,
  deploymentTarget,
  deps,
}: {
  output: string
  sdk: string
  deploymentTarget: string
  deps: SwiftPMBuildResult
}): string | undefined {
  if (!deps.objects.length) return undefined
  const dir = join(output, 'swift-packages')
  mkdirSync(dir, { recursive: true })
  const dylib = join(dir, 'OneSwiftPMDeps.dylib')
  const target = 'arm64-apple-macos' + deploymentTarget
  const hash = createHash('sha256')
    .update(sdk)
    .update(target)
    .update(JSON.stringify(deps.linkFlags))
  for (const obj of deps.objects) hash.update(obj).update(readFileSync(obj))
  const identity = hash.digest('hex')
  if (
    existsSync(dylib) &&
    existsSync(dylib + '.inputs') &&
    readFileSync(dylib + '.inputs', 'utf8') === identity
  ) {
    return dylib
  }
  // runner-toolchain-platform: darwin
  execFileSync(
    'xcrun',
    [
      'swiftc',
      '-sdk',
      sdk,
      '-target',
      target,
      '-emit-library',
      '-o',
      dylib,
      '-Xlinker',
      '-install_name',
      '-Xlinker',
      '@rpath/OneSwiftPMDeps.dylib',
      '-Xlinker',
      '-rpath',
      '-Xlinker',
      '@loader_path',
      ...deps.objects,
      ...deps.linkFlags,
    ],
    { stdio: 'inherit', windowsHide: true },
  )
  writeFileSync(dylib + '.inputs', identity)
  return dylib
}
