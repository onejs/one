import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  cpSync,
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
import {
  androidArchiveInputsFile,
  androidBundletool,
  unpackAndroidArchives,
} from './archive-inputs'

const PACKAGER_FILE = fileURLToPath(import.meta.url)
const HOST_RULES = fileURLToPath(new URL('peach-host.pro', import.meta.url))

// a release key; the passwords stay in these environment variables so they never
// reach a command line
export interface AndroidReleaseSigning {
  keystore: string
  alias: string
  storePassword: string
  keyPassword: string
}

interface AndroidApk {
  output: string
  unsigned?: boolean
  // signs with this key instead of the generated debug key, and writes the Play
  // upload bundle beside the APK
  signing?: AndroidReleaseSigning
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
  const signing = inputs.signing
  const bundle = signing && inputs.output.replace(/\.apk$/, '') + '.aab'
  const key = inputs.unsigned ? undefined : (signing?.keystore ?? debugKey(output))
  const bundletool = bundle && (await androidBundletool())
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
  if (signing) fingerprint.update(`signing\0${signing.alias}\0`)
  for (const file of [...java, ...jars, ...archives])
    hashFile(fingerprint.update(basename(file)).update('\0'), file)
  if (resources) hashTree(fingerprint.update('resources\0'), resources)
  if (assets) hashTree(fingerprint.update('assets\0'), assets)
  hashTree(fingerprint.update('libraries\0'), join(libraries, 'lib'))
  const digest = fingerprint.digest('hex')
  const receipt = inputs.output + '.inputs'
  const outputs = bundle ? [inputs.output, bundle] : [inputs.output]
  if (
    existsSync(receipt) &&
    outputs.every((file) => existsSync(file)) &&
    readFileSync(receipt, 'utf8') === [digest, ...outputs.map(apkIdentity)].join('\n')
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
    const link = [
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
      ...(libraryResources.length
        ? ['--auto-add-overlay', ...compiledResources.flatMap((file) => ['-R', file])]
        : compiledResources),
    ]
    run(aapt2, [
      'link',
      '-o',
      unsigned,
      '--proguard',
      resourceRules,
      ...(namespaces.length
        ? ['--java', symbols, '--extra-packages', namespaces.join(':')]
        : []),
      ...link,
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
        ...(signing
          ? [
              '--ks-key-alias',
              signing.alias,
              '--ks-pass',
              'env:' + signing.storePassword,
              '--key-pass',
              'env:' + signing.keyPassword,
            ]
          : ['--ks-pass', 'pass:android']),
        '--out',
        artifact,
        aligned,
      ])
    }
    const signedBundle =
      signing && bundletool
        ? packageAndroidBundle({
            staging,
            aapt2,
            link,
            dex,
            libraries,
            archiveLibraries: [...supplied],
            bundletool,
            signing,
          })
        : undefined
    if (bundle && signedBundle) renameSync(signedBundle, bundle)
    const pendingReceipt = join(staging, 'inputs')
    renameSync(artifact, inputs.output)
    writeFileSync(pendingReceipt, [digest, ...outputs.map(apkIdentity)].join('\n'))
    renameSync(pendingReceipt, receipt)
    return inputs.output
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
}

// the Play upload bundle holds the same manifest, resources, code and libraries
// as the APK, with resources linked in protobuf form
function packageAndroidBundle({
  staging,
  aapt2,
  link,
  dex,
  libraries,
  archiveLibraries,
  bundletool,
  signing,
}: {
  staging: string
  aapt2: string
  link: string[]
  dex: string[]
  libraries: string
  archiveLibraries: [location: string, path: string][]
  bundletool: string
  signing: AndroidReleaseSigning
}) {
  const proto = join(staging, 'proto.apk')
  run(aapt2, ['link', '--proto-format', '-o', proto, ...link])
  const module = join(staging, 'base')
  mkdirSync(join(module, 'manifest'), { recursive: true })
  run('unzip', ['-q', proto, '-d', module])
  renameSync(
    join(module, 'AndroidManifest.xml'),
    join(module, 'manifest/AndroidManifest.xml'),
  )
  mkdirSync(join(module, 'dex'))
  for (const file of dex) copyFileSync(file, join(module, 'dex', basename(file)))
  cpSync(join(libraries, 'lib'), join(module, 'lib'), { recursive: true })
  for (const [location, path] of archiveLibraries)
    cpSync(path, join(module, 'lib', location), { recursive: true })
  const base = join(staging, 'base.zip')
  run('jar', ['--create', '--no-manifest', '--file', base, '-C', module, '.'])
  // native libraries stay stored and 16 KB aligned, as in the APK
  const config = join(staging, 'BundleConfig.json')
  writeFileSync(
    config,
    JSON.stringify({
      optimizations: {
        uncompressNativeLibraries: { enabled: true, alignment: 'PAGE_ALIGNMENT_16K' },
      },
    }),
  )
  const unsigned = join(staging, 'unsigned.aab')
  run('java', [
    '-jar',
    bundletool,
    'build-bundle',
    '--modules=' + base,
    '--config=' + config,
    '--output=' + unsigned,
  ])
  const signed = join(staging, 'signed.aab')
  run('jarsigner', [
    '-keystore',
    signing.keystore,
    '-storepass:env',
    signing.storePassword,
    '-keypass:env',
    signing.keyPassword,
    '-signedjar',
    signed,
    unsigned,
    signing.alias,
  ])
  return signed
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
