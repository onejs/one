import { createHash, randomUUID } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { readFile } from 'node:fs/promises'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { generation } from '../../../one-v3/native/apple/sdk-generation.json'
import {
  generateAppSdk,
  writeSdkNativeSupport,
  type SdkLinkSelection,
} from '../../../one-v3/native/apple/sdk-generator/app'
import { sdkTableRevision } from '../../../one-v3/native/apple/sdk-generator/cache'
import { sdkVersion } from '../../../one-v3/native/apple/sdk-generator/graph'
import { builderArchive } from '../../scripts/builder-archive'
import type { AppleSdkPlatform } from '../../../one-v3/native/apple/sdk-generator/target'

export interface OneNativeControlsSDKInput {
  files: ReadonlyMap<string, string>
  modules: readonly string[]
  defines?: readonly string[]
  reemitForWasi?: (diagnostic: string) => Promise<ReadonlyMap<string, string> | undefined>
}

const CONTROLS_MANIFEST = 'manifest.json'

interface CachedControlsInputs {
  files: Map<string, string>
  modules: string[]
  defines: string[]
}

function isStringArray(value: unknown): value is string[] {
  return Array.isArray(value) && value.every((item) => typeof item === 'string')
}

export function oneSdkControlsCacheKey(
  frameworks: readonly string[],
  selection: SdkLinkSelection | undefined,
): string {
  const normalizedSelection = selection
    ? {
        entries: [...selection.entries]
          .sort(([a], [b]) => a.localeCompare(b))
          .map(([name, ids]) => [name, [...ids].sort((a, b) => a - b)]),
        protocols: [...selection.protocols].sort(),
      }
    : null
  return createHash('sha256')
    .update(
      JSON.stringify([generation, sdkTableRevision(), frameworks, normalizedSelection]),
    )
    .digest('hex')
}

function readCachedControlsInputs(directory: string): CachedControlsInputs | undefined {
  const manifestPath = join(directory, CONTROLS_MANIFEST)
  let raw: unknown
  try {
    raw = JSON.parse(readFileSync(manifestPath, 'utf8'))
  } catch (error) {
    if (
      error instanceof SyntaxError ||
      (error instanceof Error && 'code' in error && error.code === 'ENOENT')
    )
      return
    throw error
  }
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return
  const modules = 'modules' in raw ? raw.modules : undefined
  const defines = 'defines' in raw ? raw.defines : undefined
  const fileNames = 'files' in raw ? raw.files : undefined
  if (!isStringArray(modules) || !isStringArray(defines) || !isStringArray(fileNames))
    return
  const files = new Map<string, string>()
  for (const name of fileNames) {
    if (!name || name.includes('/') || name.includes('\\') || name === '..') return
    const filePath = join(directory, name)
    if (!existsSync(filePath)) return
    files.set(name, readFileSync(filePath, 'utf8'))
  }
  return { files, modules, defines }
}

export async function oneSdkInputs(
  frameworks: string[],
  selection: SdkLinkSelection | undefined,
  platform: AppleSdkPlatform = 'ios',
) {
  if (!frameworks.length) return null
  const generated = await generateAppSdk(frameworks, console.info, selection, platform)
  return {
    ...generated,
    support(directory: string, sdk: string) {
      return writeSdkNativeSupport(directory, sdk).swiftFlags
    },
  }
}

const sdkRoot = join(import.meta.dirname, '../../../one-v3/native/apple/sdk')

// both public in onejs/one, relative to the repository
export const sdkGeneratorDirectory = 'packages/one-v3/native/apple/sdk-generator'
export const sdkRuntimeFile = 'packages/one-v3/native/apple/ios/SDK/OneSDKRuntime.swift'

// every framework an app can import, by the declarations One publishes
export function typedSdkFrameworks(platform: AppleSdkPlatform) {
  return readdirSync(join(sdkRoot, platform + '-types'))
    .filter((name) => name.endsWith('.d.ts'))
    .map((name) => name.slice(0, -'.d.ts'.length))
    .sort()
}

// the one/ios frameworks a One release precompiles. the other typed ones ship as Swift
// that an installed build compiles when an app imports them
export const iosSdkFrameworks = [
  'AppTrackingTransparency',
  'Contacts',
  'CoreFoundation',
  'CoreGraphics',
  'CoreText',
  'DeviceCheck',
  'Dispatch',
  'EventKit',
  'Foundation',
  'LocalAuthentication',
  'Network',
  'PDFKit',
  'UIKit',
  'UniformTypeIdentifiers',
  'WebKit',
]

export async function oneSdkControlsInputs(
  frameworks: string[],
  selection: SdkLinkSelection | undefined,
): Promise<OneNativeControlsSDKInput | undefined> {
  if (!frameworks.length) return
  // the mac re-emitter maps diagnostics against sources from its selected sdk.
  const portableKey = oneSdkControlsCacheKey(frameworks, selection)
  const key =
    process.platform === 'darwin'
      ? createHash('sha256').update(portableKey).update(sdkVersion()).digest('hex')
      : portableKey
  const cacheRoot = join(homedir(), '.cache', 'one', 'sdk-controls-inputs')
  const cacheDir = join(cacheRoot, key)
  const archive = builderArchive('one-sdk-controls-inputs', key)
  // the SDK-specific archive can outlive the portable copy Linux reads.
  async function publishPortable(names: Iterable<string>) {
    if (!archive || key === portableKey) return
    const portable = builderArchive('one-sdk-controls-inputs', portableKey)
    if (portable && !(await portable.exists()))
      await portable.publish(cacheDir, [CONTROLS_MANIFEST, ...names])
  }
  let cached = readCachedControlsInputs(cacheDir)
  if (!cached && archive) {
    const restored = await archive.restore(cacheDir, (dir) =>
      Boolean(readCachedControlsInputs(dir)),
    )
    if (restored) cached = readCachedControlsInputs(cacheDir)
  }
  if (cached) {
    await publishPortable(cached.files.keys())
    let reemitter:
      | Promise<NonNullable<Awaited<ReturnType<typeof oneSdkInputs>>>>
      | undefined
    return {
      ...cached,
      ...(process.platform === 'darwin'
        ? {
            async reemitForWasi(diagnostic: string) {
              reemitter ??= oneSdkInputs(frameworks, selection).then((result) => {
                if (!result) throw new Error('One SDK inputs unavailable for WASI reemit')
                return result
              })
              return (await reemitter).reemitForWasi(diagnostic)
            },
          }
        : {}),
    }
  }
  if (process.platform !== 'darwin') {
    throw new Error(
      `One SDK bindings ${key.slice(0, 16)} are not in the fleet cache; generate them on macOS first.`,
    )
  }
  const sdk = await oneSdkInputs(frameworks, selection)
  if (!sdk) return
  const files = new Map<string, string>()
  for (const [name, file] of sdk.files) files.set(name, await readFile(file, 'utf8'))
  const modules = frameworks.map((name) => `${name}_${sdk.generation}`)
  const defines = sdk.swiftFlags.filter((_, index) => sdk.swiftFlags[index - 1] === '-D')
  const fileNames = [...files.keys()].sort()
  mkdirSync(cacheRoot, { recursive: true })
  const stage = `${cacheDir}.${process.pid}.${randomUUID()}.tmp`
  try {
    mkdirSync(stage, { recursive: true })
    for (const [name, source] of files) writeFileSync(join(stage, name), source)
    writeFileSync(
      join(stage, CONTROLS_MANIFEST),
      JSON.stringify({ modules, defines, files: fileNames }),
    )
    try {
      renameSync(stage, cacheDir)
    } catch (error) {
      if (!existsSync(join(cacheDir, CONTROLS_MANIFEST))) throw error
    }
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
  await Promise.all([
    archive?.publish(cacheDir, [CONTROLS_MANIFEST, ...fileNames]),
    publishPortable(fileNames),
  ])
  return {
    files,
    modules,
    defines,
    reemitForWasi: sdk.reemitForWasi,
  }
}
