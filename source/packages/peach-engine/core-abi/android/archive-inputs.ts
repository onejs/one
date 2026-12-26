import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { copyFileSync, mkdirSync, mkdtempSync, writeFileSync } from 'node:fs'
import { basename, extname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { removeRetrying } from '@one/bundler/host-files'
import { downloadVerifiedFile } from '@one/native-engine/verified-download'
import { hashFileBytes } from '../build/file-hash'
import { storedModule } from '../build/store'
import {
  extractZip,
  openZip,
  readZipEntry,
  readZipFile,
  type ZipArchive,
  zipEntryNames,
} from '../build/zip'
import { androidServicesGradle } from './gradle'
import { androidBuildTools, androidBunNdk, androidSdk } from './sdk'

export const androidArchiveInputsFile = fileURLToPath(import.meta.url)

export const androidEffectSources = ['OneNativeBlurView.kt', 'OneNativeMaskView.kt'].map(
  (file) => join(import.meta.dirname, 'effects', file),
)

export async function androidEffectArchives() {
  const sdk = androidSdk()
  const templates = [
    'native-sources/settings.gradle',
    'services/build.gradle',
    'services/gradle.properties',
    'native-sources/standalone.gradle',
  ].map((file) => join(import.meta.dirname, file))
  const key = createHash('sha256')
  for (const path of [...androidEffectSources, ...templates])
    hashFileBytes(key, path).update('\0')
  const built = await storedModule(
    'android-host-effects',
    key.digest('hex'),
    ['files'],
    async (cache) => {
      const project = mkdtempSync(join(cache, 'gradle-'))
      try {
        const library = join(project, 'native-sources')
        mkdirSync(join(library, 'authored'), { recursive: true })
        mkdirSync(join(library, 'src/main'), { recursive: true })
        for (const template of templates) {
          const name = basename(template)
          const target =
            name === 'standalone.gradle'
              ? join(library, 'build.gradle')
              : join(project, name)
          copyFileSync(template, target)
        }
        writeFileSync(join(library, 'src/main/AndroidManifest.xml'), '<manifest />\n')
        writeFileSync(join(library, 'dependencies.json'), '[]\n')
        for (const source of androidEffectSources)
          copyFileSync(source, join(library, 'authored', basename(source)))
        const [java, ...gradle] = await androidServicesGradle()
        execFileSync(
          java,
          [
            ...gradle,
            '--no-daemon',
            '--max-workers',
            process.env.TM_EXEC_CPU_CORES ?? '8',
            '-p',
            project,
            '-PoneAndroidNdk=' + basename(process.env.ANDROID_NDK_ROOT ?? androidBunNdk),
            '-PoneAndroidNamespace=dev.onejs.onenative.effects',
            '-Pandroid.aapt2FromMavenOverride=' + androidBuildTools(sdk).aapt2,
            ':native-sources:assembleRelease',
          ],
          { stdio: 'inherit', windowsHide: true },
        )
        const archive = 'one-android-host-effects.aar'
        copyFileSync(
          join(library, 'build/outputs/aar/native-sources-release.aar'),
          join(cache, archive),
        )
        return { files: [archive] }
      } finally {
        await removeRetrying(project, { force: true, recursive: true })
      }
    },
  )
  return built.files.map((file) => join(built.directory, file))
}

export async function androidCredentialArchives(includeBiometric: boolean) {
  const base = 'https://dl.google.com/dl/android/maven2/androidx'
  const credentials = [
    base + '/credentials/credentials/1.5.0/credentials-1.5.0.aar',
    '00162f3d0244a42a8b9527f3cc6fb3bf36d655960c65b979bef250e5116f1453',
  ] as const
  const biometric = [
    base + '/biometric/biometric/1.1.0/biometric-1.1.0.aar',
    '270c7b7d99942d5ec1dd88594e4648feb33d8e31d8c3c2ab2321d49d9abdfc1f',
  ] as const
  return downloadAndroidLibraries(
    includeBiometric ? [credentials, biometric] : [credentials],
  )
}

// builds and checks Android App Bundles; the release jar carries its dependencies
export async function androidBundletool() {
  const [jar] = await downloadAndroidLibraries([
    [
      'https://github.com/google/bundletool/releases/download/1.18.3/bundletool-all-1.18.3.jar',
      'a099cfa1543f55593bc2ed16a70a7c67fe54b1747bb7301f37fdfd6d91028e29',
    ],
  ])
  return jar
}

async function downloadAndroidLibraries(
  libraries: readonly (readonly [string, string])[],
) {
  const key = createHash('sha256').update(JSON.stringify(libraries)).digest('hex')
  const module = await storedModule(
    'one-android-host-archives',
    key,
    ['files'],
    async (directory) => {
      const files = await Promise.all(
        libraries.map(async ([url, sha256]) => {
          const file = basename(url)
          await downloadVerifiedFile({
            url,
            sha256,
            destPath: join(directory, file),
            label: file,
          })
          return file
        }),
      )
      return { files }
    },
  )
  return module.files.map((file) => join(module.directory, file))
}

// the classes an Android library carries: a jar's own, or those of an aar's classes.jar
export function androidArchiveClasses(file: string) {
  const classes = (archive: ZipArchive) =>
    zipEntryNames(archive).filter((name) => name.endsWith('.class'))
  using archive = readZipFile(file)
  if (extname(file) === '.jar') return classes(archive)
  if (!archive.entries.has('classes.jar')) return []
  return classes(openZip(readZipEntry(archive, 'classes.jar'), `${file}!/classes.jar`))
}

export function unpackAndroidArchives(
  paths: readonly string[],
  staging: string,
  app?: {
    abis: ReadonlySet<string>
    excludeNativeLibraries: readonly string[]
    excludeOneResources: readonly string[]
  },
) {
  return paths.map((path, index) => {
    const directory = join(staging, `archive-${index}`)
    using archive = readZipFile(path)
    const manifest = readZipEntry(archive, 'AndroidManifest.xml').toString('utf8')
    const name = manifest.match(/\bpackage\s*=\s*"([a-z][\w]*(?:\.[a-z][\w]*)+)"/i)?.[1]
    if (!name) throw new Error(`Android archive missing a package name: ${path}`)
    const files = zipEntryNames(archive)
    const jarFiles = files.filter((file) =>
      /^(?:classes\.jar|libs\/[\w.-]+\.jar)$/.test(file),
    )
    const resourceFiles = files.filter(
      (file) =>
        /^res\/[\w+-]+\/[\w.-]+\.[\w]+$/.test(file) &&
        (name !== 'dev.onejs.one' || !app?.excludeOneResources.includes(file)),
    )
    const assetFiles = app
      ? files.filter((file) => /^assets(?:\/(?!\.{1,2}(?:\/|$))[\w.+ -]+)+$/.test(file))
      : []
    const nativeLibraries = app
      ? files.filter((file) => {
          const library = /^jni\/([\w-]+)\/(lib[\w.+-]+\.so)$/.exec(file)
          return (
            library &&
            app.abis.has(library[1]!) &&
            !app.excludeNativeLibraries.includes(library[2]!)
          )
        })
      : []
    const rules =
      app && files.includes('proguard.txt') ? join(directory, 'proguard.txt') : null
    const resources = join(directory, 'res')
    const manifestFile = join(directory, 'AndroidManifest.xml')
    mkdirSync(directory, { recursive: true })
    writeFileSync(manifestFile, manifest)
    const entries = [
      ...jarFiles,
      ...resourceFiles,
      ...assetFiles,
      ...nativeLibraries,
      ...(rules ? ['proguard.txt'] : []),
    ]
    if (entries.length) extractZip(archive, directory, entries)
    return {
      name,
      manifest: manifestFile,
      jars: jarFiles.map((file) => join(directory, file)),
      rules,
      resources: resourceFiles.length ? resources : null,
      assets: assetFiles.length ? join(directory, 'assets') : null,
      nativeLibraries: nativeLibraries.map((file) => ({
        path: join(directory, file),
        location: file.slice('jni/'.length),
      })),
    }
  })
}
