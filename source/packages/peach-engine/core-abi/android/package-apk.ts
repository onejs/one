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
  statSync,
  writeFileSync,
} from 'node:fs'
import { availableParallelism, homedir } from 'node:os'
import { basename, delimiter, dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { removeRetrying, removeRetryingSync } from '@one/bundler/host-files'
import { posixSeparators } from '@one/bundler/host-paths'
import { hashTree, storedModule } from '../build/store'
import { extractZip, readZipFile, writeForwardSlashEntryNames } from '../build/zip'
import {
  androidArchiveInputsFile,
  androidBundletool,
  unpackAndroidArchives,
} from './archive-inputs'
import { runJava } from './java'
import { androidBuildTools, androidBuildToolsVersion, androidSdk, jdkTool } from './sdk'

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
  // dexes without R8, so a development build reuses each library's dex across apps
  development?: boolean
  // the unstripped native libraries as <abi>/<name>.so, which a crash reporter needs to
  // symbolicate the stripped ones the APK carries
  nativeSymbols?: string
}

function run(tool: string, args: string[]) {
  execFileSync(tool, args, { stdio: 'inherit', windowsHide: true })
}

// aapt2 on Windows names each file below a folder of an assets directory with `\`, as
// assets/fonts\a.ttf, which Android's AssetManager never finds
function linkResources(aapt2: string, output: string, options: string[]) {
  run(aapt2, ['link', '-o', output, ...options])
  if (process.platform === 'win32') writeForwardSlashEntryNames(output)
}

// the SDK pieces a build reads, checked together so one message names everything missing
export function sdkTools(compileSdk: number, ndk?: string, extra: string[] = []) {
  const sdk = androidSdk()
  const platform = `android-${compileSdk === 37 ? '37.0' : compileSdk}`
  const commandLineTools = join(sdk, 'cmdline-tools')
  const installed = existsSync(commandLineTools)
    ? readdirSync(commandLineTools)
        .sort((a, b) => b.localeCompare(a, 'en', { numeric: true }))
        .map((name) => join(commandLineTools, name, 'lib'))
        .find((path) =>
          existsSync(
            join(path, 'build-system/manifest-merger/tools.manifest-merger.jar'),
          ),
        )
    : undefined
  const missing = [
    ...(installed ? [] : ['cmdline-tools;latest']),
    ...[
      `build-tools;${androidBuildToolsVersion}`,
      `platforms;${platform}`,
      ...(ndk ? [`ndk;${ndk}`] : []),
      ...extra,
    ].filter((name) => !existsSync(join(sdk, ...name.split(';')))),
  ]
  if (!installed || missing.length)
    throw new Error(
      `Install these Android SDK packages from Android Studio's SDK Manager, or run:\n  sdkmanager ${missing.map((name) => `"${name}"`).join(' ')}`,
    )
  return {
    sdk,
    manifestTools: [
      join(installed, 'apkanalyzer-classpath.jar'),
      join(installed, 'build-system/manifest-merger/tools.manifest-merger.jar'),
    ],
    tools: androidBuildTools(sdk),
    api: join(sdk, 'platforms', platform, 'android.jar'),
  }
}

function hashFile(hash: ReturnType<typeof createHash>, path: string) {
  return hash.update(readFileSync(path)).update('\0')
}

function apkIdentity(path: string) {
  const { dev, ino, size, mtimeNs } = statSync(path, { bigint: true })
  return `${dev}:${ino}:${size}:${mtimeNs}`
}

// the debug key Android's own tools share across projects, so one dev, one build and
// Android Studio builds of an app replace each other on a device
function debugKey() {
  const directory = process.env.ANDROID_USER_HOME ?? join(homedir(), '.android')
  const key = join(directory, 'debug.keystore')
  if (existsSync(key)) return key
  mkdirSync(directory, { recursive: true })
  const staging = mkdtempSync(join(directory, '.signing-'))
  try {
    const pending = join(staging, 'debug.keystore')
    run(jdkTool('keytool'), [
      '-genkeypair',
      '-keystore',
      pending,
      '-storepass',
      'android',
      '-keypass',
      'android',
      '-alias',
      'androiddebugkey',
      '-keyalg',
      'RSA',
      '-keysize',
      '2048',
      '-validity',
      '10000',
      '-dname',
      'CN=Android Debug,O=Android,C=US',
    ])
    try {
      linkSync(pending, key)
    } catch (error) {
      if (!(error instanceof Error && 'code' in error && error.code === 'EEXIST'))
        throw error
    }
    return key
  } finally {
    removeRetryingSync(staging, { recursive: true, force: true })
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
    development = false,
    nativeSymbols,
  } = inputs
  const { tools, api, manifestTools } = sdkTools(inputs.compileSdk)
  const output = dirname(inputs.output)
  mkdirSync(output, { recursive: true })
  const signing = inputs.signing
  const bundle = signing && inputs.output.replace(/\.apk$/, '') + '.aab'
  const key = inputs.unsigned ? undefined : (signing?.keystore ?? debugKey())
  const bundletool = bundle && (await androidBundletool())
  const { aapt2, d8: r8, zipalign, apksigner } = tools
  const sdkIdentity = JSON.stringify([
    api,
    tools.directory,
    ...[api, aapt2, r8, zipalign, apksigner, ...manifestTools].map(apkIdentity),
  ])
  const fingerprint = createHash('sha256').update(
    JSON.stringify([sdkIdentity, minSdk, targetSdk, excludeNativeLibraries, development]),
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
  if (nativeSymbols) hashTree(fingerprint.update('symbols\0'), nativeSymbols)
  const digest = fingerprint.digest('hex')
  const receipt = inputs.output + '.inputs'
  // what Play Console and crash reporters read to symbolicate this build's Kotlin and native frames
  const mapping = development ? undefined : join(output, 'mapping.txt')
  const symbolArchive = nativeSymbols && join(output, 'native-debug-symbols.zip')
  const outputs = [inputs.output, bundle, mapping, symbolArchive].filter(
    (file): file is string => file !== undefined,
  )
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
    runJava('java', [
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
      ...(assets ? ['-A', assets, '-0', '.font'] : []),
      ...unpacked.flatMap((archive) => (archive.assets ? ['-A', archive.assets] : [])),
      ...(libraryResources.length
        ? ['--auto-add-overlay', ...compiledResources.flatMap((file) => ['-R', file])]
        : compiledResources),
    ]
    linkResources(aapt2, unsigned, [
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
    const archiveJars = unpacked.flatMap((archive) => archive.jars)
    const { dex, map } =
      sources.length || jars.length || archiveJars.length
        ? await compileDex(
            sources,
            jars,
            archiveJars,
            [
              HOST_RULES,
              resourceRules,
              ...unpacked.flatMap((archive) => (archive.rules ? [archive.rules] : [])),
            ],
            r8,
            api,
            minSdk,
            sdkIdentity,
            development,
          )
        : { dex: [], map: undefined }
    if (mapping) {
      if (!map) throw new Error('R8 wrote no mapping for this release build')
      copyFileSync(map, mapping)
    }
    if (symbolArchive)
      runJava('jar', [
        '--create',
        '--no-manifest',
        '--file',
        symbolArchive,
        '-C',
        nativeSymbols!,
        '.',
      ])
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
    runJava('jar', [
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
      runJava('java', [
        // the heap and stack apksigner's wrappers start it with; its conscrypt loads a native
        // library, which JDK 24+ warns about on every run
        '-Xmx1024M',
        '-Xss1m',
        '--enable-native-access=ALL-UNNAMED',
        '-jar',
        apksigner,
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
            mapping,
            nativeSymbols,
          })
        : undefined
    if (bundle && signedBundle) renameSync(signedBundle, bundle)
    const pendingReceipt = join(staging, 'inputs')
    renameSync(artifact, inputs.output)
    writeFileSync(pendingReceipt, [digest, ...outputs.map(apkIdentity)].join('\n'))
    renameSync(pendingReceipt, receipt)
    return inputs.output
  } finally {
    await removeRetrying(staging, { recursive: true, force: true })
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
  mapping,
  nativeSymbols,
}: {
  staging: string
  aapt2: string
  link: string[]
  dex: string[]
  libraries: string
  archiveLibraries: [location: string, path: string][]
  bundletool: string
  signing: AndroidReleaseSigning
  mapping?: string
  nativeSymbols?: string
}) {
  const proto = join(staging, 'proto.apk')
  linkResources(aapt2, proto, ['--proto-format', ...link])
  const module = join(staging, 'base')
  mkdirSync(join(module, 'manifest'), { recursive: true })
  extractZip(readZipFile(proto), module)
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
  runJava('jar', ['--create', '--no-manifest', '--file', base, '-C', module, '.'])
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
  runJava('java', [
    '-jar',
    bundletool,
    'build-bundle',
    '--modules=' + base,
    '--config=' + config,
    '--output=' + unsigned,
    // Play Console reads the R8 mapping and native symbols from the bundle's metadata
    ...(mapping
      ? [`--metadata-file=com.android.tools.build.obfuscation/proguard.map:${mapping}`]
      : []),
    ...(nativeSymbols
      ? readdirSync(nativeSymbols, { recursive: true, encoding: 'utf8' })
          .filter((file) => file.endsWith('.so'))
          .sort()
          .map(
            (file) =>
              `--metadata-file=com.android.tools.build.debugsymbols/${posixSeparators(file)}.sym:${join(nativeSymbols, file)}`,
          )
      : []),
  ])
  const signed = join(staging, 'signed.aab')
  run(jdkTool('jarsigner'), [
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

function compileJava(java: string[], jars: string[], api: string, classes: string) {
  mkdirSync(classes, { recursive: true })
  if (java.length)
    runJava('javac', [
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
  return readdirSync(classes, { recursive: true, encoding: 'utf8' })
    .filter((name) => name.endsWith('.class'))
    .map((name) => join(classes, name))
}

const dexFiles = (directory: string) =>
  readdirSync(directory)
    .filter((file) => /^classes\d*\.dex$/.test(file))
    .sort()
    .map((file) => join(directory, file))

// a release shrinks the host to what the app reaches: peach and nitro classes stay whole for JNI.
// a development build skips shrinking, as Android's own debug builds do: the libraries dex once
// into the store for every app, and only the app's own classes dex per build. the archives'
// libraries change only with their versions and the host's jars with each runtime, so each set
// dexes on its own and a new runtime redexes only the host
// bound JVM ergonomics so D8/R8 do not default to host-wide thread pools or 25% of
// 500 GiB builder RAM on shared machines.
function dexJvmFlags(): string[] {
  const granted = Number(
    process.env.TM_EXEC_CPU_CORES || process.env.CONTRAST_HEAVY_CPU_CORES || 0,
  )
  const cap = Math.min(8, Math.max(1, availableParallelism()))
  const cores =
    Number.isInteger(granted) && granted > 0 ? Math.min(granted, cap) : Math.min(4, cap)
  return [`-XX:ActiveProcessorCount=${cores}`, '-Xmx4g']
}

async function compileDex(
  java: string[],
  hostJars: string[],
  archiveJars: string[],
  rules: string[],
  r8: string,
  api: string,
  minSdk: number,
  sdkIdentity: string,
  development: boolean,
) {
  const jvmFlags = dexJvmFlags()
  const d8 = (args: string[]) =>
    runJava('java', [
      ...jvmFlags,
      '-cp',
      r8,
      'com.android.tools.r8.D8',
      '--min-api',
      String(minSdk),
      '--lib',
      api,
      ...args,
    ])
  const jars = [...hostJars, ...archiveJars]
  const dexLibraries = async (libraries: string[], classpath: string[]) =>
    libraries.length
      ? (
          await storedModule(
            'one-android-library-dex',
            classpath
              .reduce(
                (key, jar) => hashFile(key, jar),
                libraries
                  .reduce(
                    (key, jar) => hashFile(key, jar),
                    createHash('sha256').update(JSON.stringify([sdkIdentity, minSdk])),
                  )
                  .update('\0classpath'),
              )
              .digest('hex'),
            ['files'],
            async (directory) => {
              d8([
                ...classpath.flatMap((jar) => ['--classpath', jar]),
                '--output',
                directory,
                ...libraries,
              ])
              return { files: dexFiles(directory) }
            },
          )
        ).files
      : []
  const libraries = development
    ? [
        ...(await dexLibraries(archiveJars, [])),
        ...(await dexLibraries(hostJars, archiveJars)),
      ]
    : []
  const fingerprint = createHash('sha256').update(
    JSON.stringify([sdkIdentity, minSdk, development]),
  )
  hashFile(fingerprint, PACKAGER_FILE)
  for (const file of [...java, ...jars, ...(development ? [] : rules)])
    hashFile(fingerprint.update(basename(file)).update('\0'), file)
  const compiled = await storedModule(
    development ? 'one-android-development-dex' : 'one-android-dex',
    fingerprint.digest('hex'),
    ['files', 'mapping'],
    async (directory) => {
      const classFiles = compileJava(java, jars, api, join(directory, 'classes'))
      if (development) {
        if (classFiles.length)
          d8([
            ...jars.flatMap((jar) => ['--classpath', jar]),
            '--output',
            directory,
            ...classFiles,
          ])
        // an APK loads classes2.dex onward beside classes.dex, so the libraries need no merge
        let index = dexFiles(directory).length
        for (const file of libraries)
          linkSync(file, join(directory, `classes${++index}.dex`))
      } else
        runJava('java', [
          ...jvmFlags,
          '-cp',
          r8,
          'com.android.tools.r8.R8',
          '--release',
          '--lib',
          api,
          '--min-api',
          String(minSdk),
          ...rules.flatMap((file) => ['--pg-conf', file]),
          '--pg-map-output',
          join(directory, 'mapping.txt'),
          '--output',
          directory,
          ...classFiles,
          ...jars,
        ])
      return {
        files: dexFiles(directory),
        mapping: development ? [] : [join(directory, 'mapping.txt')],
      }
    },
  )
  return { dex: compiled.files, map: compiled.mapping[0] }
}
