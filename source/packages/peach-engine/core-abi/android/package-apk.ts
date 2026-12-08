import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  linkSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { basename, delimiter, dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { hashTree, storedModule } from '../build/store'
import { androidArchiveInputsFile, unpackAndroidArchives } from './archive-inputs'

const PACKAGER_FILE = fileURLToPath(import.meta.url)
const HOST_RULES = fileURLToPath(new URL('peach-host.pro', import.meta.url))

interface AndroidApk {
  output: string
  unsigned?: boolean
  manifest: string
  minSdk: number
  targetSdk: number
  compileSdk: number
  resources?: string
  assets?: string
  libraries: string
  java?: string[]
  jars?: string[]
  archives?: string[]
  excludeNativeLibraries?: string[]
}

function run(tool: string, args: string[]) {
  execFileSync(tool, args, { stdio: 'inherit' })
}

export function sdkTools(compileSdk: number) {
  const sdk = process.env.ANDROID_HOME
  if (!sdk) throw new Error('source the Android SDK environment first')
  const commandLineTools = join(sdk, 'cmdline-tools')
  const installed = readdirSync(commandLineTools)
    .sort((a, b) => b.localeCompare(a, 'en', { numeric: true }))
    .map((name) => join(commandLineTools, name, 'lib'))
    .find((path) =>
      existsSync(join(path, 'build-system/manifest-merger/tools.manifest-merger.jar')),
    )
  if (!installed) throw new Error('install Android SDK command-line tools')
  return {
    manifestTools: [
      join(installed, 'apkanalyzer-classpath.jar'),
      join(installed, 'build-system/manifest-merger/tools.manifest-merger.jar'),
    ],
    tools: join(sdk, 'build-tools/37.0.0'),
    api: join(
      sdk,
      'platforms',
      `android-${compileSdk === 37 ? '37.0' : compileSdk}`,
      'android.jar',
    ),
  }
}

function hashFile(hash: ReturnType<typeof createHash>, path: string) {
  return hash.update(readFileSync(path)).update('\0')
}

function apkIdentity(path: string) {
  const { dev, ino, size, mtimeNs } = statSync(path, { bigint: true })
  return `${dev}:${ino}:${size}:${mtimeNs}`
}

function debugKey(output: string) {
  const key = join(output, 'debug.keystore')
  if (existsSync(key)) return key
  const staging = mkdtempSync(join(output, '.signing-'))
  try {
    const pending = join(staging, 'debug.keystore')
    run('keytool', [
      '-genkeypair',
      '-keystore',
      pending,
      '-storepass',
      'android',
      '-alias',
      'debug',
      '-keyalg',
      'RSA',
      '-validity',
      '10000',
      '-dname',
      'CN=debug',
    ])
    try {
      linkSync(pending, key)
    } catch (error) {
      if (!(error instanceof Error && 'code' in error && error.code === 'EEXIST'))
        throw error
    }
    return key
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
}

export async function packageAndroidApk(inputs: AndroidApk) {
  const {
    minSdk,
    targetSdk,
    manifest,
    resources,
    assets,
    libraries,
    java = [],
    jars = [],
    archives = [],
    excludeNativeLibraries = [],
  } = inputs
  const { tools, api, manifestTools } = sdkTools(inputs.compileSdk)
  const output = dirname(inputs.output)
  mkdirSync(output, { recursive: true })
  const key = inputs.unsigned ? undefined : debugKey(output)
  const aapt2 = join(tools, 'aapt2')
  const r8 = join(tools, 'lib', 'd8.jar')
  const zipalign = join(tools, 'zipalign')
  const apksigner = join(tools, 'apksigner')
  const sdkIdentity = JSON.stringify([
    api,
    tools,
    ...[api, aapt2, r8, zipalign, apksigner, ...manifestTools].map(apkIdentity),
  ])
  const fingerprint = createHash('sha256').update(
    JSON.stringify([sdkIdentity, minSdk, targetSdk, excludeNativeLibraries]),
  )
  hashFile(fingerprint, PACKAGER_FILE)
  hashFile(fingerprint, HOST_RULES)
  if (archives.length && androidArchiveInputsFile !== PACKAGER_FILE)
    hashFile(fingerprint, androidArchiveInputsFile)
  hashFile(fingerprint, manifest)
  if (key) hashFile(fingerprint, key)
  for (const file of [...java, ...jars, ...archives])
    hashFile(fingerprint.update(basename(file)).update('\0'), file)
  if (resources) hashTree(fingerprint.update('resources\0'), resources)
  if (assets) hashTree(fingerprint.update('assets\0'), assets)
  hashTree(fingerprint.update('libraries\0'), join(libraries, 'lib'))
  const digest = fingerprint.digest('hex')
  const receipt = inputs.output + '.inputs'
  if (
    existsSync(receipt) &&
    existsSync(inputs.output) &&
    readFileSync(receipt, 'utf8') === `${digest}\n${apkIdentity(inputs.output)}`
  )
    return inputs.output

  const staging = mkdtempSync(join(output, '.apk-'))
  try {
    const compiled = join(staging, 'resources.zip')
    if (resources) run(aapt2, ['compile', '--dir', resources, '-o', compiled])
    const unpacked = unpackAndroidArchives(archives, staging)
    const mergedManifest = join(staging, 'AndroidManifest.xml')
    run('java', [
      '-cp',
      manifestTools.join(delimiter),
      'com.android.manifmerger.Merger',
      '--main',
      manifest,
      '--out',
      mergedManifest,
      '--property',
      `MIN_SDK_VERSION=${minSdk}`,
      '--property',
      `TARGET_SDK_VERSION=${targetSdk}`,
      '--remove-tools-declarations',
      ...(unpacked.length
        ? ['--libs', unpacked.map((archive) => archive.manifest).join(delimiter)]
        : []),
    ])
    const libraryResources: string[] = []
    for (const [index, archive] of unpacked.entries()) {
      if (!archive.resources) continue
      const output = join(staging, `resources-${index}.zip`)
      run(aapt2, ['compile', '--dir', archive.resources, '-o', output])
      libraryResources.push(output)
    }
    const symbols = join(staging, 'symbols')
    const namespaces = [...new Set(unpacked.map((archive) => archive.name))]
    const compiledResources = [...libraryResources, ...(resources ? [compiled] : [])]
    const unsigned = join(staging, 'unsigned.apk')
    // keep rules for every class the merged manifest and resources name
    const resourceRules = join(staging, 'aapt-rules.pro')
    run(aapt2, [
      'link',
      '-o',
      unsigned,
      '--proguard',
      resourceRules,
      '--manifest',
      mergedManifest,
      '-I',
      api,
      '--min-sdk-version',
      String(minSdk),
      '--target-sdk-version',
      String(targetSdk),
      ...(assets ? ['-A', assets] : []),
      ...unpacked.flatMap((archive) => (archive.assets ? ['-A', archive.assets] : [])),
      ...(namespaces.length
        ? ['--java', symbols, '--extra-packages', namespaces.join(':')]
        : []),
      ...(libraryResources.length
        ? ['--auto-add-overlay', ...compiledResources.flatMap((file) => ['-R', file])]
        : compiledResources),
    ])
    const generated = namespaces.length
      ? readdirSync(symbols, { recursive: true, encoding: 'utf8' })
          .filter((file) => file.endsWith('.java'))
          .sort()
          .map((file) => join(symbols, file))
      : []
    const sources = [...java, ...generated]
    const classJars = [...jars, ...unpacked.flatMap((archive) => archive.jars)]
    const dex =
      sources.length || classJars.length
        ? await compileDex(
            sources,
            classJars,
            [
              HOST_RULES,
              resourceRules,
              ...unpacked.flatMap((archive) => (archive.rules ? [archive.rules] : [])),
            ],
            r8,
            api,
            minSdk,
            sdkIdentity,
          )
        : []
    const hostLibraries = join(libraries, 'lib')
    const abis = new Set(
      readdirSync(hostLibraries, { withFileTypes: true })
        .filter((entry) => entry.isDirectory())
        .map((entry) => entry.name),
    )
    const archiveLibraries = join(staging, 'lib')
    const supplied = new Map<string, string>()
    const excluded = new Set(excludeNativeLibraries)
    for (const archive of unpacked) {
      for (const { path, location } of archive.nativeLibraries) {
        if (excluded.has(basename(location))) continue
        if (!abis.has(location.slice(0, location.indexOf('/')))) continue
        const host = join(hostLibraries, location)
        const previous = supplied.get(location) ?? host
        if (existsSync(previous)) {
          if (!readFileSync(previous).equals(readFileSync(path)))
            throw new Error(
              `Conflicting Android native library ${location} from ${archive.name}`,
            )
          continue
        }
        const destination = join(archiveLibraries, location)
        mkdirSync(dirname(destination), { recursive: true })
        renameSync(path, destination)
        supplied.set(location, destination)
      }
    }
    run('jar', [
      '--update',
      '--no-manifest',
      '--no-compress',
      '--file',
      unsigned,
      '-C',
      libraries,
      'lib',
      ...[...supplied.keys()].flatMap((location) => [
        '-C',
        staging,
        join('lib', location),
      ]),
      ...dex.flatMap((file) => ['-C', dirname(file), basename(file)]),
    ])
    const aligned = join(staging, 'aligned.apk')
    run(zipalign, ['-P', '16', '4', unsigned, aligned])
    let artifact = aligned
    if (key) {
      artifact = join(staging, 'signed.apk')
      run(apksigner, [
        'sign',
        '--v4-signing-enabled',
        'false',
        '--ks',
        key,
        '--ks-pass',
        'pass:android',
        '--out',
        artifact,
        aligned,
      ])
    }
    const pendingReceipt = join(staging, 'inputs')
    writeFileSync(pendingReceipt, `${digest}\n${apkIdentity(artifact)}`)
    renameSync(artifact, inputs.output)
    renameSync(pendingReceipt, receipt)
    return inputs.output
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
}

// shrinks the host to what the app reaches: peach and nitro classes stay whole for JNI
async function compileDex(
  java: string[],
  jars: string[],
  rules: string[],
  r8: string,
  api: string,
  minSdk: number,
  sdkIdentity: string,
) {
  const fingerprint = createHash('sha256').update(JSON.stringify([sdkIdentity, minSdk]))
  hashFile(fingerprint, PACKAGER_FILE)
  for (const file of [...java, ...jars, ...rules])
    hashFile(fingerprint.update(basename(file)).update('\0'), file)
  const compiled = await storedModule(
    'one-android-dex',
    fingerprint.digest('hex'),
    ['files'],
    async (directory) => {
      const classes = join(directory, 'classes')
      mkdirSync(classes, { recursive: true })
      if (java.length)
        run('javac', [
          // generated R.java carries UTF-8 text whatever the host locale
          '-encoding',
          'UTF-8',
          '--release',
          '8',
          '-classpath',
          [api, ...jars].join(delimiter),
          '-d',
          classes,
          ...java,
        ])
      const classFiles = readdirSync(classes, { recursive: true, encoding: 'utf8' })
        .filter((name) => name.endsWith('.class'))
        .map((name) => join(classes, name))
      run('java', [
        '-cp',
        r8,
        'com.android.tools.r8.R8',
        '--release',
        '--lib',
        api,
        '--min-api',
        String(minSdk),
        ...rules.flatMap((file) => ['--pg-conf', file]),
        '--output',
        directory,
        ...classFiles,
        ...jars,
      ])
      return {
        files: readdirSync(directory)
          .filter((file) => /^classes\d*\.dex$/.test(file))
          .sort()
          .map((file) => join(directory, file)),
      }
    },
  )
  return compiled.files
}
