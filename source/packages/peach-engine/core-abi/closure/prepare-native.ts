import { execFileSync, spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { once } from 'node:events'
import {
  existsSync,
  lstatSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { availableParallelism } from 'node:os'
import { basename, dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { tryWithKernelLock, withKernelLock } from '../../../../scripts/lib/kernel-lock.ts'
import {
  spawnOwnedProcessGroup,
  terminateProcessTree,
} from '../../../one-native-engine/src/process-group.ts'
import {
  headR2Object,
  listR2Objects,
  loadBuilderR2Credentials,
  R2PreconditionFailed,
  readR2Object,
  requireR2Config,
  uploadToR2,
} from '../../scripts/s3.ts'
import { androidClang, type AndroidClang } from '../android/sdk.ts'
import {
  builderHome,
  ensureNativeIncludeLink,
  nativeSkiaAndroidNdk,
  nativeSkiaArguments,
  nativeSkiaLibraries,
  nativeSkiaMacOSTarget,
  nativeSkiaTree,
  prepareNativeSkiaSource,
} from './nativeSkia.ts'

const here = dirname(fileURLToPath(import.meta.url))
const native = resolve(here, '../../native')
const [target = 'host', operation, ...extra] = process.argv.slice(2)
const android = target === 'android' || target === 'android-x86_64'
const ios = target === 'ios-simulator' || target === 'ios'
if (
  (target !== 'host' && !ios && !android) ||
  (operation !== undefined && operation !== '--check' && operation !== '--publish') ||
  extra.length
) {
  throw new Error(
    'usage: prepare-native.ts [host|ios-simulator|ios|android|android-x86_64] [--check|--publish]',
  )
}
const source = nativeSkiaTree(target)
const skia = process.env.PEACH_CLOSURE_SKIA ?? source.skia
const keyed = !process.env.PEACH_CLOSURE_SKIA && !process.env.PEACH_CLOSURE_LIBS
const libraries = process.env.PEACH_CLOSURE_LIBS ?? nativeSkiaLibraries(target)
const lock = libraries + '.lock'
const cacheBucket = 'soot-cf-demo-files'

// a caller that is stopped leaves this process running under another parent
const caller = process.ppid
setInterval(() => {
  if (process.ppid !== caller) process.exit(1)
}, 1_000).unref()

if (operation) {
  if (!keyed) throw new Error(`${operation} requires the keyed native Skia inputs`)
  loadBuilderR2Credentials()
  requireR2Config()
  // only a Mac can name its toolchain. elsewhere, an archive of these sources from any Mac counts.
  const anyToolchain = operation === '--check' && ios && process.platform !== 'darwin'
  const key = anyToolchain ? archiveKeyPrefix() : sharedArchiveKey()
  if (operation === '--check') {
    const published = anyToolchain
      ? (await listR2Objects(key, cacheBucket)).length > 0
      : await archivePublished(key)
    console.error(`prepare-native: ${published ? 'found' : 'missing'} ${key}`)
    process.stdout.write(published ? 'true\n' : 'false\n')
  } else {
    await publishMissingArchive(key)
  }
} else {
  await withKernelLock(lock, async () => {
    if (keyed && existsSync(join(libraries, 'source-key'))) return
    const cacheKey = keyed ? optionalArchiveKey() : undefined
    if (cacheKey && (await fetchArchive(cacheKey, libraries))) return
    console.error(
      `prepare-native: building ${target} Skia (${cacheKey ? `fleet archive unavailable: ${cacheKey}` : 'no shared archive key'})`,
    )
    if (!(await build(libraries, cacheKey))) {
      if (cacheKey && (await fetchArchive(cacheKey, libraries))) return
      throw new Error(`prepare-native: ${cacheKey} was published, then could not be read`)
    }
    writeFileSync(
      join(libraries, 'source-key'),
      keyed ? basename(libraries) : `custom:${skia}`,
    )
    if (cacheKey) {
      try {
        await publishArchive(cacheKey, libraries)
      } catch (error) {
        console.error(`prepare-native: could not publish ${cacheKey}: ${String(error)}`)
      }
    }
  })
}

async function archivePublished(key: string) {
  return Boolean(await headR2Object(key, undefined, cacheBucket))
}

async function publishMissingArchive(key: string) {
  // include the compiler and sdk in the producer's work directory so a warm
  // local build from another toolchain cannot be uploaded under this key.
  const output = join(dirname(libraries), '.publish', basename(key, '.tar.gz'))
  const acquire = process.env.TM_WINDOW === 'heavy' ? tryWithKernelLock : withKernelLock
  const result = await acquire(lock, async () => {
    if (await archivePublished(key)) {
      console.error(`prepare-native: found ${key}`)
    } else {
      if (!existsSync(join(output, 'source-key'))) {
        console.error(`prepare-native: building ${target} Skia for ${key}`)
        if (await build(output, key))
          writeFileSync(join(output, 'source-key'), basename(libraries))
      }
      if (existsSync(join(output, 'source-key'))) await publishArchive(key, output)
      else console.error(`prepare-native: found ${key} published by another builder`)
    }
    rmSync(output, { recursive: true, force: true })
  })
  if (result === null) {
    console.log('prepare-native: Skia lock busy')
    process.exitCode = 75
  }
}

// perf: two Macs that miss the same archive both start it. the later one stops and takes the
// published archive instead of finishing a build of up to 23 minutes.
async function build(output: string, cacheKey?: string) {
  const published = new AbortController()
  const watch = setInterval(async () => {
    if (cacheKey && (await archivePublished(cacheKey).catch(() => false)))
      published.abort()
  }, 30_000)
  try {
    await compile(output, published.signal)
  } finally {
    clearInterval(watch)
  }
  return !published.signal.aborted
}

async function compile(output: string, stop: AbortSignal) {
  if (!process.env.PEACH_CLOSURE_SKIA) prepareNativeSkiaSource(source)
  const includes = join(output, 'include')
  ensureNativeIncludeLink(join(includes, 'modules/canvaskit/peach'), native, undefined, {
    replaceSymlink: true,
  })
  // the simulator or device sdk reaches dawn's cmake through SDKROOT
  const environment = { ...process.env }
  const macOS = nativeSkiaMacOSTarget(target)
  if (macOS) environment.MACOSX_DEPLOYMENT_TARGET = macOS
  if (ios) {
    environment.SDKROOT = spawnSync('xcrun', ['--sdk', sdk(), '--show-sdk-path'], {
      encoding: 'utf8',
    }).stdout.trim()
    environment.IPHONEOS_DEPLOYMENT_TARGET = '17.0'
  }
  const granted =
    Number(process.env.TM_EXEC_CPU_CORES) || Number(process.env.CONTRAST_HEAVY_CPU_CORES)
  // a shared Mac is full of other jobs: a build nobody admitted takes a few cores, not all
  const open = process.env.CI
    ? availableParallelism()
    : Math.min(4, availableParallelism())
  const cores = String(Math.max(1, granted || open))
  if (!granted && !process.env.CI)
    console.error(
      `prepare-native: no cores were granted, so this builds on ${cores}. start it with \`tm run\` for more`,
    )
  mkdirSync(output, { recursive: true })
  writeFileSync(join(output, 'args.gn'), nativeSkiaArguments(target, [includes, here]))
  await run(join(skia, 'bin/gn'), ['gen', output, '--root=' + skia], environment, stop)
  // a fresh host only has skia's pinned ninja.
  const ninja = join(skia, 'third_party/ninja/ninja')
  const prefixFlags =
    process.platform !== 'win32'
      ? `-ffile-prefix-map=${source.root}=/build/skia -ffile-prefix-map=${builderHome}=/build`
      : ''
  const clang = android ? androidClang(nativeSkiaAndroidNdk(output), target) : undefined
  if (clang && process.platform === 'darwin') {
    const tools = join(output, 'build-tools')
    // apple ar discards elf object files when dawn combines its library
    ensureNativeIncludeLink(join(tools, 'ar'), clang.ar, undefined, {
      replaceSymlink: true,
    })
    environment.PATH = `${tools}:${environment.PATH ?? ''}`
  }
  const cmakeEnv: NodeJS.ProcessEnv = {
    ...environment,
    PEACH_NESTED_NINJA_JOBS: cores,
    ...(prefixFlags
      ? {
          PEACH_PREFIX_MAP_FLAGS: prefixFlags,
          CFLAGS: [environment.CFLAGS, prefixFlags].filter(Boolean).join(' '),
          CXXFLAGS: [environment.CXXFLAGS, prefixFlags].filter(Boolean).join(' '),
        }
      : {}),
  }
  // dawn builds its own tint. the standalone tint target is for the skslc host tool.
  await run(ninja, ['-C', output, '-j1', 'dawn_cmake'], cmakeEnv, stop)
  await run(
    ninja,
    [
      '-C',
      output,
      '-j' + cores,
      'skia',
      'skparagraph',
      'skshaper',
      'skunicode_icu',
      'pathops',
    ],
    { ...environment, PEACH_NESTED_NINJA_JOBS: '1' },
    stop,
  )
  if (clang && !stop.aborted) await takeSharedICUData(output, clang)
}

// Skia's Android ICU carries the whole 9 MB data table. Peach text everywhere else reads the
// pinned 0.86 MB set Skia ships for Flutter, whose line breaking keeps the Thai, Lao, Khmer
// and Burmese dictionaries, so the Android archive takes that set in its place
async function takeSharedICUData(output: string, clang: AndroidClang) {
  const data = join(skia, 'third_party/externals/icu/flutter/icudtl.dat')
  const assembly = join(output, 'icudtl_dat.S')
  const member = join(output, 'libicu.icudtl_dat.o')
  writeFileSync(
    assembly,
    [
      '.section .rodata',
      '.globl icudt78_dat',
      '.type icudt78_dat, @object',
      '.p2align 4',
      'icudt78_dat:',
      `.incbin ${JSON.stringify(data)}`,
      `.size icudt78_dat, ${readFileSync(data).length}`,
      '',
    ].join('\n'),
  )
  await run(clang.cc, [clang.target, '-c', assembly, '-o', member], process.env)
  const archive = join(output, 'libicu.a')
  await run(clang.ar, ['d', archive, 'libicu.icudtl_dat.o'], process.env)
  await run(clang.ar, ['r', archive, member], process.env)
  rmSync(assembly)
  rmSync(member)
}

async function run(
  command: string,
  argv: string[],
  env: NodeJS.ProcessEnv,
  stop?: AbortSignal,
) {
  if (stop?.aborted) return
  // ninja gives each step a process group of its own, so dawn's nested ninja outlived a
  // stopped build. the guard ends the whole tree even when this process is killed outright
  const child =
    process.platform === 'win32'
      ? spawn(command, argv, { stdio: 'inherit', env })
      : spawnOwnedProcessGroup(command, argv, { env, output: ['inherit', 'inherit'] })
  const end = () => void terminateProcessTree(child)
  stop?.addEventListener('abort', end)
  const [code] = await once(child, 'close')
  stop?.removeEventListener('abort', end)
  if (!stop?.aborted && code !== 0) process.exit(code ?? 1)
}

function sdk() {
  if (target === 'ios') return 'iphoneos'
  if (target === 'ios-simulator') return 'iphonesimulator'
  return 'macosx'
}

function optionalArchiveKey() {
  loadBuilderR2Credentials()
  if (
    !process.env.R2_ENDPOINT ||
    !process.env.R2_ACCESS_KEY ||
    !process.env.R2_SECRET_KEY
  ) {
    console.error('prepare-native: no fleet R2 credentials, so no shared archive cache')
    return undefined
  }
  return sharedArchiveKey()
}

function archiveKeyPrefix() {
  return `builder-cache/closure-native/${target}/${basename(libraries)}-`
}

// apple archives additionally identify the compiler and sdk that built them.
function sharedArchiveKey() {
  const darwin = process.platform === 'darwin'
  const toolchain = android
    ? target === 'android'
      ? 'linux'
      : process.platform
    : [
        process.platform,
        process.arch,
        // the version line alone: the rest names where this host installed the toolchain
        execFileSync(
          darwin ? 'xcrun' : 'clang',
          darwin ? ['clang', '--version'] : ['--version'],
          {
            encoding: 'utf8',
          },
        ).split('\n')[0],
        darwin
          ? execFileSync('xcrun', ['--sdk', sdk(), '--show-sdk-build-version'], {
              encoding: 'utf8',
            })
          : '',
      ].join('\n')
  const digest = createHash('sha256').update(toolchain).digest('hex').slice(0, 16)
  return `${archiveKeyPrefix()}${digest}.tar.gz`
}

async function fetchArchive(key: string, output: string) {
  const bytes = await readR2Object(key, 60_000, cacheBucket)
  if (!bytes) return false
  const staging = mkdtempSync(output + '.fetch-')
  try {
    const archive = join(staging, 'archive.tar.gz')
    const extracted = join(staging, 'archive')
    writeFileSync(archive, bytes)
    mkdirSync(extracted)
    execFileSync('tar', ['-xzf', archive, '-C', extracted])
    if (!existsSync(join(extracted, 'source-key')))
      throw new Error(`${key} holds no source-key`)
    // an interrupted local build leaves objects nothing else reads
    rmSync(output, { recursive: true, force: true })
    renameSync(extracted, output)
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
  console.error(`prepare-native: fetched ${key}`)
  return true
}

// regular files only, without ninja state or the include link, so the archive is valid on any host
async function publishArchive(key: string, output: string) {
  const files = [
    'source-key',
    'args.gn',
    'gen',
    'obj/src/pathops',
    ...readdirSync(output).filter(
      (name) => /^lib.*\.a$/.test(name) && name !== 'libtint_combined.a',
    ),
  ]
  const links = files.flatMap((name) => {
    const path = join(output, name)
    const entry = lstatSync(path)
    if (entry.isSymbolicLink()) return [path]
    if (!entry.isDirectory()) return []
    return readdirSync(path, { recursive: true, withFileTypes: true })
      .filter((child) => child.isSymbolicLink())
      .map((child) => join(child.parentPath, child.name))
  })
  if (links.length) throw new Error(`prepared archive holds links: ${links.join(', ')}`)
  const staging = mkdtempSync(output + '.publish-')
  try {
    const archive = join(staging, 'archive.tar.gz')
    execFileSync('tar', ['-czf', archive, '--exclude', '*.d', '-C', output, ...files])
    await uploadToR2(
      key,
      readFileSync(archive),
      'application/gzip',
      undefined,
      true,
      cacheBucket,
    )
    console.error(`prepare-native: published ${key}`)
  } catch (error) {
    if (!(error instanceof R2PreconditionFailed)) throw error
    console.error(`prepare-native: found ${key} published by another builder`)
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
}
