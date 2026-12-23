import { execFileSync, spawn } from 'node:child_process'
import {
  appendFileSync,
  constants,
  copyFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  renameSync,
  rmSync,
} from 'node:fs'
import { basename, dirname, join } from 'node:path'
import { parseArgs } from 'node:util'
import { z } from 'zod'
import {
  requireLinuxReleaseHost,
  stageRuntimeArchivePrefix,
} from '../../../packages/one-native-engine/src/nativeRelease'
import { androidBunNdk } from '../../../packages/peach-engine/core-abi/android/sdk'
import {
  appleRuntimeManifest,
  appleToolchain,
} from '../../../packages/peach-engine/core-abi/apple/runtime'
import { iosSdkFrameworks } from '../../../packages/peach-engine/core-abi/build/one-sdk'
import {
  oneAndroidRuntimeSourceKey,
  oneLinuxRuntimeSourceKey,
  oneRuntimeSourceKey,
  oneRuntimeSourceKeys,
} from '../../../packages/peach-engine/core-abi/closure/ios-native-link-cache'
import {
  builderHome,
  nativeSkiaLibraries,
} from '../../../packages/peach-engine/core-abi/closure/nativeSkia'
import { mapLimit } from '../../../src/helpers/mapLimit'
import { installedXcodeDeveloperDir } from '../../lib/conformance-env'
import { heavyCommand, nativeBuildHeavyCores } from '../../lib/heavy-admission'
import { withKernelLock } from '../../lib/kernel-lock'
import { packRuntimeCompanion } from './headless-renderer'
import { enterOneBun } from './host-bun'
import {
  packAndroidRuntime,
  packAppleRuntime,
  packLinuxRuntime,
  packNativeToolchain,
  packWindowsRuntime,
} from './pack-native'
import { beginRehearsal, fileSHA256, releaseRepo } from './rehearsal-receipt'
import { packRehearsalWeb } from './rehearse-web'
import {
  availableReleaseStore,
  openReleaseStore,
  releasePinFor,
  releaseStorePrefix,
  sha256,
} from './release-store'
import { buildStageRuntime, stageRuntimeFiles, stageRuntimeKey } from './stage-runtime'
import type { AndroidRuntimeTarget } from '../../../packages/peach-engine/core-abi/android/runtime'

const targets = [
  { build: 'ios', sdk: 'iphoneos' },
  { build: 'ios-simulator', sdk: 'iphonesimulator' },
  { build: 'macos', sdk: 'macosx' },
] as const
const appleSlices = targets.flatMap((target) =>
  (target.sdk === 'macosx' ? [false] : [false, true]).map((reactNative) => ({
    target,
    reactNative,
    name: target.sdk + (reactNative ? '-react-native' : ''),
  })),
)
function appleIndexKey(
  { name, target, reactNative }: (typeof appleSlices)[number],
  commit?: string,
) {
  return `runtimes/${name}/${appleRuntimeFingerprint(target.sdk, commit, reactNative)}.json`
}
const digest = z.string().regex(/^[a-f0-9]{64}$/)
const artifactIndex = z.object({
  fingerprint: digest,
  archive: digest,
  name: z.string().regex(/^[\w.-]+\.tgz$/),
  sdkFrameworks: z.array(z.string()),
})
type Rehearsal = Awaited<ReturnType<typeof beginRehearsal>>
type Source = Pick<Rehearsal, 'root' | 'verifySource'>
type Store = ReturnType<typeof openReleaseStore>
type AppleSDK = (typeof targets)[number]['sdk']

function run(args: string[], env = process.env) {
  const [command, commandArgs] = heavyCommand(args, nativeBuildHeavyCores())
  execFileSync(command, commandArgs, { cwd: releaseRepo, env, stdio: 'inherit' })
}

function runAsync(args: string[], env = process.env): Promise<void> {
  const [command, commandArgs] = heavyCommand(args, nativeBuildHeavyCores())
  return new Promise((resolve, reject) => {
    const child = spawn(command, commandArgs, {
      cwd: releaseRepo,
      env,
      stdio: 'inherit',
    })
    child.once('error', reject)
    child.once('exit', (code, signal) => {
      if (code === 0) resolve()
      else reject(new Error(`${command} exited ${signal ?? code}`))
    })
  })
}

// releases build, fingerprint and rehearse with the oldest released xcode One supports (never
// the oracle's beta): its kit's swift interfaces serve every newer compiler. found by build on
// every fleet mac whatever its xcode-select default
if (process.platform === 'darwin')
  process.env.DEVELOPER_DIR = installedXcodeDeveloperDir('27B52')
const toolchains = new Map<AppleSDK, ReturnType<typeof appleToolchain>>()
const appleSourceKeys = new Map<string, string>()
const androidSourceKeys = new Map<string, string>()

// a runtime is identified by the native inputs it compiles and the Apple toolchain,
// never by the commit, so a JS-only revision reuses it. without a commit it keys the checkout
export function appleRuntimeFingerprint(
  sdk: AppleSDK,
  commit?: string,
  reactNative = false,
) {
  let sources = commit ? appleSourceKeys.get(commit) : undefined
  if (!sources) {
    sources = oneRuntimeSourceKey(releaseRepo, commit)
    if (!sources) throw new Error('Unable to fingerprint the One runtime native inputs')
    if (commit) appleSourceKeys.set(commit, sources)
  }
  const toolchain = toolchains.get(sdk) ?? appleToolchain(sdk)
  toolchains.set(sdk, toolchain)
  const inputs = [sources, sdk, toolchain]
  return sha256(
    Buffer.from(
      JSON.stringify(
        sdk === 'macosx'
          ? inputs
          : [...inputs, iosSdkFrameworks, ...(reactNative ? ['react-native'] : [])],
      ),
    ),
  )
}

// the Android runtimes build on Linux from the pinned Bun engines and NDK
const androidTargets = ['android', 'android-x86_64'] as const
export function androidRuntimeFingerprint(
  target: AndroidRuntimeTarget,
  commit?: string,
  reactNative = false,
) {
  let sources = commit ? androidSourceKeys.get(commit) : undefined
  if (!sources) {
    sources = oneAndroidRuntimeSourceKey(releaseRepo, commit)
    if (!sources)
      throw new Error('Unable to fingerprint the One Android runtime native inputs')
    if (commit) androidSourceKeys.set(commit, sources)
  }
  return sha256(
    Buffer.from(
      JSON.stringify([
        sources,
        target,
        androidBunNdk,
        ...(reactNative ? ['react-native'] : []),
      ]),
    ),
  )
}

// one archive per fingerprint: the builder cache, then the private store, then a build
async function cachedArtifact(
  source: Source,
  kind: string,
  fingerprint: string,
  store: Store | undefined,
  build: (staging: string) => Promise<{ archive: string; sdkFrameworks: string[] }>,
) {
  const cache = join(builderHome, 'builders/cache/one-v3-release', kind, fingerprint)
  const indexPath = join(cache, 'index.json')
  mkdirSync(join(cache, '..'), { recursive: true })
  let inStore = false
  return withKernelLock(cache + '.lock', async () => {
    if (existsSync(indexPath)) {
      console.log(`Reusing ${kind} ${fingerprint.slice(0, 12)} from the builder cache`)
    } else {
      const staging = cache + '.stage'
      rmSync(staging, { recursive: true, force: true })
      mkdirSync(staging)
      const stored = await store?.read(`${kind}/${fingerprint}.json`)
      if (stored) {
        const index = artifactIndex.parse(JSON.parse(stored.toString('utf8')))
        if (index.fingerprint !== fingerprint)
          throw new Error(`Wrong ${kind} index for ${fingerprint}`)
        await Bun.write(join(staging, index.name), await store!.archive(index.archive))
        await Bun.write(join(staging, 'index.json'), JSON.stringify(index))
        console.log(
          `Reusing ${kind} ${fingerprint.slice(0, 12)} from the private release store`,
        )
        inStore = true
      } else {
        console.log(`Building ${kind} ${fingerprint.slice(0, 12)}`)
        const { archive, sdkFrameworks } = await build(staging)
        await Bun.write(
          join(staging, 'index.json'),
          JSON.stringify({
            fingerprint,
            archive: await fileSHA256(archive),
            name: basename(archive),
            sdkFrameworks,
          } satisfies z.infer<typeof artifactIndex>),
        )
      }
      renameSync(staging, cache)
    }
    const index = artifactIndex.parse(JSON.parse(readFileSync(indexPath, 'utf8')))
    const artifact = join(source.root, 'apple-artifacts', index.name)
    mkdirSync(join(artifact, '..'), { recursive: true })
    copyFileSync(join(cache, index.name), artifact, constants.COPYFILE_FICLONE)
    return { kind, index, artifact, inStore }
  })
}

// serialize heavy Apple native builds within one process so concurrent R2
// restores overlap while cache-miss builds never oversubscribe the Mac slot.
let appleBuildTurn: Promise<void> = Promise.resolve()
function withAppleBuildTurn<T>(fn: () => Promise<T>): Promise<T> {
  const prev = appleBuildTurn
  let release!: () => void
  appleBuildTurn = new Promise<void>((resolve) => {
    release = resolve
  })
  return prev.then(fn).finally(release)
}

async function appleRuntime(
  source: Source,
  { build, sdk }: (typeof targets)[number],
  store: Store | undefined,
  reactNative = false,
) {
  const variant = reactNative ? '-react-native' : ''
  const fingerprint = appleRuntimeFingerprint(sdk, undefined, reactNative)
  const runtime = await cachedArtifact(
    source,
    `runtimes/${sdk}${variant}`,
    fingerprint,
    store,
    async (staging) =>
      withAppleBuildTurn(async () => {
        const slice = join(source.root, 'slices', sdk + variant)
        // one producer tree per target keeps engine rebuilds incremental
        const work = join(
          builderHome,
          'builders/cache/one-v3-release/producer',
          build + variant,
        )
        await withKernelLock(work + '.lock', async () => {
          const skiaTarget = build === 'macos' ? 'host' : build
          if (!existsSync(join(nativeSkiaLibraries(skiaTarget), 'source-key')))
            await runAsync([
              process.execPath,
              'packages/peach-engine/core-abi/closure/prepare-native.ts',
              skiaTarget,
            ])
          if (build === 'macos')
            await runAsync([
              process.execPath,
              'packages/peach-engine/core-abi/macos/build.ts',
              '--out',
              work,
              '--runtime-out',
              slice,
            ])
          else
            await runAsync(
              [
                process.execPath,
                'packages/peach-engine/core-abi/closure/build.ts',
                build,
                'react',
              ],
              {
                ...process.env,
                PEACH_CLOSURE_OUT: work,
                PEACH_HOST_RUNTIME_OUT: slice,
                PEACH_HOST_RUNTIME_SDK_FRAMEWORKS: iosSdkFrameworks.join(','),
                ...(reactNative ? { PEACH_HOST_RUNTIME_REACT_NATIVE: '1' } : {}),
              },
            )
        })
        source.verifySource()
        if (appleRuntimeFingerprint(sdk, undefined, reactNative) !== fingerprint)
          throw new Error(`${sdk}${variant} runtime inputs changed while it built`)
        const archive = await packAppleRuntime(staging, slice)
        const { sdkFrameworks } = appleRuntimeManifest(slice)
        rmSync(slice, { recursive: true, force: true })
        return { archive, sdkFrameworks }
      }),
  )
  return { sdk: sdk + variant, ...runtime }
}

export async function androidRuntime(
  source: Source,
  store: Store | undefined,
  target: AndroidRuntimeTarget,
  reactNative = false,
) {
  const variant = reactNative ? '-react-native' : ''
  const fingerprint = androidRuntimeFingerprint(target, undefined, reactNative)
  const runtime = await cachedArtifact(
    source,
    `runtimes/${target}${variant}`,
    fingerprint,
    store,
    async (staging) => {
      if (process.platform !== 'linux' || process.arch !== 'x64')
        throw new Error(
          'The Android runtime for this source is not stored; build it on Linux x86_64 with produce.ts --android --store',
        )
      const slice = join(source.root, 'slices', target + variant)
      const work = join(
        builderHome,
        'builders/cache/one-v3-release/producer',
        target + variant,
      )
      await withKernelLock(work + '.lock', () =>
        runAsync([
          process.execPath,
          '--no-env-file',
          'packages/peach-engine/core-abi/android/produce-runtime.ts',
          target,
          '--out',
          slice,
          '--work',
          work,
          ...(reactNative ? ['--react-native'] : []),
        ]),
      )
      source.verifySource()
      if (androidRuntimeFingerprint(target, undefined, reactNative) !== fingerprint)
        throw new Error('Android runtime inputs changed while it built')
      const archive = await packAndroidRuntime(staging, slice)
      rmSync(slice, { recursive: true, force: true })
      return { archive, sdkFrameworks: [] }
    },
  )
  return { sdk: target + variant, ...runtime }
}

function linuxRuntimeFingerprint() {
  const sources = oneLinuxRuntimeSourceKey(releaseRepo)
  if (!sources) throw new Error('Unable to fingerprint the One Linux runtime inputs')
  return sha256(Buffer.from(JSON.stringify([sources, 'linux-x64'])))
}

// builds inside linux-host-proof.sh's image, which has GTK's headers
export async function linuxRuntime(source: Source, store: Store | undefined) {
  const fingerprint = linuxRuntimeFingerprint()
  const runtime = await cachedArtifact(
    source,
    'runtimes/linux-x64',
    fingerprint,
    store,
    async (staging) => {
      requireLinuxReleaseHost()
      const slice = join(source.root, 'slices/linux-x64')
      const work = join(builderHome, 'builders/cache/one-v3-release/producer/linux-x64')
      await withKernelLock(work + '.lock', async () => {
        await runAsync([
          process.execPath,
          '--no-env-file',
          'packages/peach-engine/core-abi/closure/prepare-native.ts',
          'host',
        ])
        await runAsync([
          process.execPath,
          '--no-env-file',
          'packages/peach-engine/core-abi/linux/build.ts',
          '--out',
          work,
          '--runtime-out',
          slice,
        ])
      })
      source.verifySource()
      if (linuxRuntimeFingerprint() !== fingerprint)
        throw new Error('Linux runtime inputs changed while it built')
      const archive = await packLinuxRuntime(staging, slice)
      rmSync(slice, { recursive: true, force: true })
      return { archive, sdkFrameworks: [] }
    },
  )
  return { sdk: 'linux-x64', ...runtime }
}

async function stageRuntime(source: Source, store: Store | undefined) {
  const fingerprint = stageRuntimeKey()
  return cachedArtifact(source, 'stage', fingerprint, store, async (staging) =>
    withAppleBuildTurn(async () => {
      const work = join(source.root, 'stage-build')
      const runtime = buildStageRuntime(work, run)
      source.verifySource()
      if (stageRuntimeKey() !== fingerprint)
        throw new Error('Stage runtime inputs changed while it built')
      const archive = join(
        staging,
        `${stageRuntimeArchivePrefix}${fingerprint.slice(0, 16)}.tgz`,
      )
      execFileSync('tar', ['-czf', archive, '-C', runtime, ...stageRuntimeFiles])
      rmSync(work, { recursive: true, force: true })
      return { archive, sdkFrameworks: [] }
    }),
  )
}

// without a commit the checkout's runtimes, edits included
export async function runtimesStored(
  store: Store,
  commit?: string,
  reads = new Map<string, Promise<boolean>>(),
) {
  const present = await Promise.all(
    [
      ...appleSlices.map((slice) => appleIndexKey(slice, commit)),
      ...androidTargets.map(
        (target) =>
          `runtimes/${target}/${androidRuntimeFingerprint(target, commit)}.json`,
      ),
      ...androidTargets.map(
        (target) =>
          `runtimes/${target}-react-native/${androidRuntimeFingerprint(target, commit, true)}.json`,
      ),
    ].map((key) => {
      const read = reads.get(key) ?? store.read(key).then(Boolean)
      reads.set(key, read)
      return read
    }),
  )
  return present.every(Boolean)
}

export function primeRuntimeSourceKeys(commit: string) {
  if (appleSourceKeys.has(commit) && androidSourceKeys.has(commit)) return
  const keys = oneRuntimeSourceKeys(releaseRepo, commit)
  if (!keys) return
  appleSourceKeys.set(commit, keys.apple)
  androidSourceKeys.set(commit, keys.android)
}

// the packed native compiler and the requested Apple runtimes
export async function produceAppleToolchain(
  source: Source,
  sdks: readonly AppleSDK[],
  store = availableReleaseStore(releaseStorePrefix),
  options: { includeReactNative?: boolean } = {},
) {
  const { includeReactNative = true } = options
  const selected = appleSlices.filter(
    ({ target, reactNative }) =>
      sdks.includes(target.sdk) && (!reactNative || includeReactNative),
  )
  const runtimes = await Promise.all(
    selected.map(({ target, reactNative }) =>
      appleRuntime(source, target, store, reactNative),
    ),
  )
  const compiler = await packNativeToolchain(join(source.root, 'apple-artifacts'), [
    ...new Set(
      runtimes.flatMap(({ sdk, index }) => (sdk === 'macosx' ? [] : index.sdkFrameworks)),
    ),
  ])
  return { compiler, runtimes }
}

// rehearsal steps 1 and 2: everything a developer installs, from this commit
export async function produceRelease(
  rehearsal: Rehearsal,
  store = availableReleaseStore(releaseStorePrefix),
  { linux = false, windowsSlice }: { linux?: boolean; windowsSlice?: string } = {},
) {
  const [linuxBuilt, web] = await Promise.all([
    Promise.all([
      ...androidTargets.flatMap((target) => [
        androidRuntime(rehearsal, store, target),
        androidRuntime(rehearsal, store, target, true),
      ]),
      ...(linux ? [linuxRuntime(rehearsal, store)] : []),
    ]),
    packRehearsalWeb(rehearsal.root, rehearsal.revision),
  ])
  await rehearsal.addArchives([web.artifact])
  await rehearsal.pass(1, 'packed the web framework and CLI')
  const [{ compiler, runtimes }, stage] = await Promise.all([
    produceAppleToolchain(
      rehearsal,
      targets.map(({ sdk }) => sdk),
      store,
    ),
    stageRuntime(rehearsal, store),
  ])
  const companions = await Promise.all(
    (['headless', 'stage'] as const).map((kind) =>
      packRuntimeCompanion(releaseRepo, stage.artifact, dirname(stage.artifact), kind),
    ),
  )
  rehearsal.verifySource()
  const packages = [
    compiler,
    ...[...runtimes, ...linuxBuilt].map(({ artifact }) => artifact),
  ]
  if (windowsSlice)
    packages.push(
      await packWindowsRuntime(join(rehearsal.root, 'windows-artifacts'), windowsSlice),
    )
  await rehearsal.addArchives([...packages, ...companions])
  await rehearsal.setRuntimes(
    [...runtimes, ...linuxBuilt].map(({ sdk, index, artifact }) => ({
      sdk,
      fingerprint: index.fingerprint,
      archive: index.archive,
      path: artifact,
    })),
  )
  await rehearsal.pass(
    2,
    `packed the iOS device, iOS Simulator, iOS React Native device and Simulator, macOS, Android arm64 and Android x86_64 runtimes (plain and React Native), the Stage runtime and the compiler${linux ? ', plus the Linux x64 runtime' : ''}${windowsSlice ? ', plus the Windows x64 runtime' : ''}`,
  )
  return { web, packages, cached: [...runtimes, ...linuxBuilt, stage] }
}

// archives first, then fingerprint indexes, then the exact-pin receipt, so a reader
// that finds a receipt finds everything it names
export async function storeRelease(
  rehearsal: Rehearsal,
  store: Store,
  { cached }: Awaited<ReturnType<typeof produceRelease>>,
) {
  const reused = new Set<string>()
  await Promise.all(
    cached.map(async ({ kind, index, artifact, inStore }) => {
      const prior = inStore
        ? undefined
        : await store.read(`${kind}/${index.fingerprint}.json`)
      if (
        inStore ||
        (prior &&
          artifactIndex.parse(JSON.parse(prior.toString('utf8'))).archive ===
            index.archive)
      )
        reused.add(artifact)
    }),
  )
  const shipped = new Set(
    rehearsal.artifacts.map(({ path }) => join(rehearsal.root, path)),
  )
  await Promise.all(
    rehearsal.artifacts.map(async ({ path, sha256: expected }) => {
      const file = join(rehearsal.root, path)
      if (reused.has(file)) return
      if ((await store.writeArchive(readFileSync(file))) !== expected)
        throw new Error('Release archive changed before upload: ' + path)
    }),
  )
  await Promise.all(
    cached.map(async ({ kind, index, artifact }) => {
      if (reused.has(artifact)) return
      if (
        !shipped.has(artifact) &&
        (await store.writeArchive(readFileSync(artifact))) !== index.archive
      )
        throw new Error('Release cache archive changed before upload: ' + artifact)
      await store.write(
        `${kind}/${index.fingerprint}.json`,
        Buffer.from(JSON.stringify(index)),
        'application/json',
      )
    }),
  )
  await store.write(
    `pins/${rehearsal.revision}.json`,
    Buffer.from(
      releasePinFor(rehearsal.revision, rehearsal.artifacts, rehearsal.runtimes),
    ),
    'application/json',
  )
}

if (import.meta.main) {
  const { positionals, values } = parseArgs({
    allowPositionals: true,
    options: {
      store: { type: 'boolean' },
      'check-stored': { type: 'boolean' },
      'plan-missing': { type: 'boolean' },
      apple: { type: 'boolean' },
      android: { type: 'boolean' },
      linux: { type: 'boolean' },
      'warm-apple': { type: 'string' },
      'windows-slice': { type: 'string' },
    },
  })
  const [output] = positionals
  if (values['plan-missing'] && (values.apple || values.android)) {
    const store = openReleaseStore(releaseStorePrefix)
    const outputFile = process.env.GITHUB_OUTPUT
    if (values.apple) {
      const checks: Array<{ name: string; key: string }> = [
        ...appleSlices.map((slice) => ({ name: slice.name, key: appleIndexKey(slice) })),
        { name: 'stage', key: `stage/${stageRuntimeKey()}.json` },
      ]
      const results = await Promise.all(
        checks.map(async ({ name, key }) => ({
          name,
          stored: Boolean(await store.read(key)),
        })),
      )
      const missing = results.filter((r) => !r.stored).map((r) => r.name)
      // each group takes one Mac runner; most slices finish faster than a runner frees.
      const half = Math.ceil(missing.length / 2)
      const groups = [missing.slice(0, half), missing.slice(half)]
        .filter((group) => group.length)
        .map((group) => group.join(' '))
      const encoded = JSON.stringify(groups)
      if (outputFile) {
        appendFileSync(
          outputFile,
          `missing=${encoded}\nhas-missing=${missing.length > 0 ? 'true' : 'false'}\n`,
        )
      }
      console.log(encoded)
      process.exit(0)
    }
    const present = await Promise.all(
      androidTargets.flatMap((target) =>
        [false, true].map(async (reactNative) => {
          const variant = reactNative ? '-react-native' : ''
          const key = `runtimes/${target}${variant}/${androidRuntimeFingerprint(target, undefined, reactNative)}.json`
          return Boolean(await store.read(key))
        }),
      ),
    )
    const needed = !present.every(Boolean)
    if (outputFile) appendFileSync(outputFile, `needed=${needed ? 'true' : 'false'}\n`)
    console.log(JSON.stringify({ needed }))
    process.exit(0)
  }
  if (values['check-stored']) {
    const store = openReleaseStore(releaseStorePrefix)
    if (values.android) {
      const present = await Promise.all(
        androidTargets.flatMap((target) =>
          [false, true].map(async (reactNative) => {
            const variant = reactNative ? '-react-native' : ''
            const key = `runtimes/${target}${variant}/${androidRuntimeFingerprint(target, undefined, reactNative)}.json`
            return Boolean(await store.read(key))
          }),
        ),
      )
      process.exit(present.every(Boolean) ? 0 : 1)
    }
    if (values['warm-apple'] === 'stage') {
      process.exit((await store.read(`stage/${stageRuntimeKey()}.json`)) ? 0 : 1)
    }
    if (values['warm-apple'] !== undefined) {
      const slice = appleSlices.find(({ name }) => name === values['warm-apple'])
      if (!slice) throw new Error('Unknown Apple runtime: ' + values['warm-apple'])
      process.exit((await store.read(appleIndexKey(slice))) ? 0 : 1)
    }
    process.exit((await runtimesStored(store)) ? 0 : 1)
  }
  if (positionals.length !== 1 || !output)
    throw new Error(
      'usage: bun produce.ts <new directory outside Contrast> [--store] [--android | --linux | --warm-apple <runtime> | --windows-slice <directory>]',
    )
  const store = values.store ? openReleaseStore(releaseStorePrefix) : undefined
  // the Linux host's own runtime, stored for the Mac release to pack
  if (values.linux) {
    await enterOneBun()
    const { index, artifact, inStore } = await linuxRuntime(
      await beginRehearsal(output),
      store,
    )
    if (store && !inStore) {
      if ((await store.writeArchive(readFileSync(artifact))) !== index.archive)
        throw new Error('Linux runtime archive changed before upload: ' + artifact)
      await store.write(
        `runtimes/linux-x64/${index.fingerprint}.json`,
        Buffer.from(JSON.stringify(index)),
        'application/json',
      )
    }
    console.log(artifact)
    process.exit(0)
  }
  // the Linux half: build and store the Android runtimes the Mac release packs
  if (values.android) {
    const missing = (
      await Promise.all(
        androidTargets.flatMap((target) =>
          [false, true].map(async (reactNative) => {
            const variant = reactNative ? '-react-native' : ''
            const key = `runtimes/${target}${variant}/${androidRuntimeFingerprint(target, undefined, reactNative)}.json`
            return { target, reactNative, key, stored: Boolean(await store?.read(key)) }
          }),
        ),
      )
    ).filter(({ stored }) => !stored)
    if (!missing.length) {
      console.log('The One Android runtimes for this source are already stored')
      process.exit(0)
    }
    await enterOneBun()
    const rehearsal = await beginRehearsal(output)
    // overlap all four Android runtime targets (distinct work/slice dirs) and
    // their R2 uploads inside the 16-core heavy window.
    await mapLimit(missing, 4, async ({ target, reactNative, key }) => {
      const { index, artifact, inStore } = await androidRuntime(
        rehearsal,
        store,
        target,
        reactNative,
      )
      if (store && !inStore) {
        if ((await store.writeArchive(readFileSync(artifact))) !== index.archive)
          throw new Error('Android runtime archive changed before upload: ' + artifact)
        await store.write(key, Buffer.from(JSON.stringify(index)), 'application/json')
      }
      console.log(artifact)
    })
    process.exit(0)
  }
  if (process.platform !== 'darwin' || process.arch !== 'arm64')
    throw new Error('One release artifacts build on an Apple Silicon Mac with Xcode')
  if (values['warm-apple'] === 'stage') {
    const key = `stage/${stageRuntimeKey()}.json`
    if (await store?.read(key)) {
      console.log('Already stored stage')
      process.exit(0)
    }
    await enterOneBun()
    const source = await beginRehearsal(output)
    const { index, artifact, inStore } = await stageRuntime(source, store)
    source.verifySource()
    if (store && !inStore) {
      if ((await store.writeArchive(readFileSync(artifact))) !== index.archive)
        throw new Error('stage runtime archive changed before upload: ' + artifact)
      await store.write(key, Buffer.from(JSON.stringify(index)), 'application/json')
    }
    process.exit(0)
  }
  if (values['warm-apple'] !== undefined) {
    const slice = appleSlices.find(({ name }) => name === values['warm-apple'])
    if (!slice) throw new Error('Unknown Apple runtime: ' + values['warm-apple'])
    const key = appleIndexKey(slice)
    if (await store?.read(key)) {
      console.log('Already stored ' + slice.name)
      process.exit(0)
    }
    await enterOneBun()
    const source = await beginRehearsal(output)
    const { index, artifact, inStore } = await appleRuntime(
      source,
      slice.target,
      store,
      slice.reactNative,
    )
    source.verifySource()
    if (store && !inStore) {
      if ((await store.writeArchive(readFileSync(artifact))) !== index.archive)
        throw new Error(
          `${slice.name} runtime archive changed before upload: ` + artifact,
        )
      await store.write(key, Buffer.from(JSON.stringify(index)), 'application/json')
    }
    process.exit(0)
  }
  if (store && (await runtimesStored(store))) {
    console.log('The One runtimes for this source are already stored')
    process.exit(0)
  }
  await enterOneBun()
  const rehearsal = await beginRehearsal(output)
  const release = await produceRelease(rehearsal, store, {
    windowsSlice: values['windows-slice'],
  })
  rehearsal.verifySource()
  if (store) await storeRelease(rehearsal, store, release)
  console.log(rehearsal.root)
}
