import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  constants,
  copyFileSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { linkFile, removeRetrying } from '@one/bundler/host-files'
import { modulePath } from '@one/bundler/host-paths'
import { oneSpecFiles } from '../../../one-native-engine/src/nitroInputs'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { hashFileBytes } from '../build/file-hash'
import { hashTree, storedModule } from '../build/store'
import { applyPatchFile } from '../build/unified-patch'
import { readZipEntry, readZipFile } from '../build/zip'
import { nitroPromiseReceiverPatch } from '../native/nitro-build'
import { androidEffectSources } from './archive-inputs'
import { androidControlSources, stageAndroidControlSources } from './control-sources'
import { androidServicesGradle } from './gradle'
import { androidNitrogenInputs, generateAndroidNitro } from './nitro-inputs'
import { androidBuildTools, androidSdk } from './sdk'
import type { androidSQLiteInputs } from './sqlite-inputs'

export function files(root: string, pattern: RegExp) {
  return existsSync(root)
    ? readdirSync(root, { recursive: true, encoding: 'utf8' })
        .map(modulePath)
        .filter((file) => pattern.test(file))
        .sort()
        .map((file) => ({ file, path: join(root, file) }))
    : []
}

function hybridName(file: string) {
  return /^Hybrid(One\w+)\.(?:kt|cpp|hpp)$/.exec(basename(file))?.[1]
}

function strings(value: unknown) {
  return Array.isArray(value) && value.every((item) => typeof item === 'string')
    ? value
    : null
}

// app nitro packages whose nitro.json autolinks c++ hybrid objects on android
function androidNitroPackages(roots: string[]) {
  return roots.flatMap((root) => {
    const manifest = join(root, 'nitro.json')
    const config: unknown = JSON.parse(readFileSync(manifest, 'utf8'))
    if (typeof config !== 'object' || config === null)
      throw new Error('invalid ' + manifest)
    const autolinking =
      'autolinking' in config &&
      typeof config.autolinking === 'object' &&
      config.autolinking !== null
        ? Object.values(config.autolinking)
        : []
    const languages = autolinking.flatMap((entry: unknown) =>
      typeof entry === 'object' &&
      entry !== null &&
      'android' in entry &&
      typeof entry.android === 'object' &&
      entry.android !== null &&
      'language' in entry.android
        ? [entry.android.language]
        : [],
    )
    if (!languages.length) return []
    if (languages.some((language) => language !== 'c++'))
      throw new Error(manifest + ' autolinks a non-c++ android hybrid object')
    const android =
      'android' in config && typeof config.android === 'object' && config.android
        ? config.android
        : null
    const library =
      android && 'androidCxxLibName' in android ? android.androidCxxLibName : null
    const namespace = strings('cxxNamespace' in config ? config.cxxNamespace : null)
    if (typeof library !== 'string' || !/^[A-Za-z_]\w*$/.test(library) || !namespace)
      throw new Error('invalid android androidCxxLibName or cxxNamespace in ' + manifest)
    const generated = join(root, 'nitrogen/generated')
    const native = join(root, 'android/src/main')
    const sources = [
      ...files(join(root, 'cpp'), /\.(?:cpp|hpp|h)$/),
      ...files(join(native, 'cpp'), /\.(?:cpp|hpp|h)$/),
      ...files(join(generated, 'shared/c++'), /\.(?:cpp|hpp)$/),
      ...files(join(generated, 'android'), /^[^/]+\.(?:cpp|hpp)$/),
    ].map(({ path }) => path)
    return [
      {
        library,
        namespace,
        sources,
        includes: [
          join(root, 'cpp'),
          join(native, 'cpp'),
          join(generated, 'shared/c++'),
          join(generated, 'android'),
        ].filter(existsSync),
        sqlite: sources.some((file) =>
          /#include\s*<sqlite3\.h>/.test(readFileSync(file, 'utf8')),
        ),
        kotlin: files(join(native, 'java'), /\.kt$/),
        hashed: [manifest, ...sources],
      },
    ]
  })
}

// the installed React Native host uses the same keyboard module as a source build
export function androidKeyboardPackage(work: string, nitro: string) {
  const root = join(work, 'one-keyboard')
  const project = join(root, 'android')
  const main = join(project, 'src/main')
  const services = join(oneNativeSources.android, 'services')
  const kotlin = join(services, 'kotlin')
  rmSync(root, { recursive: true, force: true })
  mkdirSync(join(main, 'assets'), { recursive: true })
  mkdirSync(join(main, 'java'), { recursive: true })
  copyFileSync(
    join(services, 'KEYBOARD-LICENSE.txt'),
    join(main, 'assets/one-keyboard-license.txt'),
  )
  cpSync(join(kotlin, 'dev/onejs/keyboard'), join(main, 'java/keyboard'), {
    recursive: true,
  })
  for (const file of [
    join(kotlin, 'com/margelo/nitro/one/HybridOneKeyboard.kt'),
    join(import.meta.dirname, 'services/android/kotlin/OneKeyboardHost.kt'),
  ])
    copyFileSync(file, join(main, 'java', basename(file)))
  const specs = oneSpecFiles([
    join(oneNativeSources.platform, 'specs/OneKeyboard.nitro.ts'),
  ])
  generateAndroidNitro(root, nitro, specs, 'OneAndroidKeyboard', {
    OneKeyboard: {
      android: { language: 'kotlin', implementationClassName: 'HybridOneKeyboard' },
    },
  })
  writeFileSync(join(main, 'AndroidManifest.xml'), '<manifest/>')
  writeFileSync(
    join(project, 'build.gradle'),
    `apply plugin: 'com.android.library'
apply plugin: 'org.jetbrains.kotlin.android'
android {
    namespace 'dev.onejs.keyboard'
    compileSdkVersion rootProject.ext.compileSdkVersion
    ndkVersion rootProject.ext.ndkVersion
    defaultConfig {
        minSdkVersion rootProject.ext.minSdkVersion
        ndk { abiFilters providers.gradleProperty('reactNativeArchitectures').get() }
        externalNativeBuild.cmake.arguments '-DANDROID_STL=c++_shared', '-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON'
    }
    buildFeatures.prefab true
    // React Native and Nitro package their own shared libraries.
    packagingOptions {
        excludes = ['**/libNitroModules.so', '**/libc++_shared.so', '**/libfbjni.so', '**/libjsi.so', '**/libreactnative.so']
    }
    sourceSets.main.java.srcDir '../nitrogen/generated/android/kotlin'
    externalNativeBuild.cmake.path 'CMakeLists.txt'
}
dependencies {
    implementation project(':react-native-nitro-modules')
    implementation 'com.facebook.react:react-android'
    implementation 'androidx.dynamicanimation:dynamicanimation-ktx:1.0.0-alpha03'
}
`,
  )
  writeFileSync(
    join(project, 'CMakeLists.txt'),
    `cmake_minimum_required(VERSION 3.22)
project(OneAndroidKeyboard)
set(CMAKE_CXX_STANDARD 20)
add_library(OneAndroidKeyboard SHARED Keyboard.cpp)
include(../nitrogen/generated/android/OneAndroidKeyboard+autolinking.cmake)
`,
  )
  writeFileSync(
    join(project, 'Keyboard.cpp'),
    `#include <fbjni/fbjni.h>
#include "OneAndroidKeyboardOnLoad.hpp"

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
  return facebook::jni::initialize(vm, [] {
    margelo::nitro::one::registerAllNatives();
  });
}
`,
  )
  return root
}

export async function stageOneAndroidServices(
  app: string,
  inputs: string,
  abi: string,
  ndk: string,
  sqlite: Awaited<ReturnType<typeof androidSQLiteInputs>> | null,
  nitroRoots: string[],
  omittedServices?: ReadonlySet<string>,
) {
  const packages = androidNitroPackages(nitroRoots)
  if (!sqlite && packages.some((item) => item.sqlite))
    throw new Error('a Nitro package includes sqlite3.h; link the app with --op-sqlite')
  const sdk = androidSdk()
  const appRequire = createRequire(resolve(app, 'package.json'))
  const nitroPackage = 'react-native-nitro-modules/package.json'
  const nitro = dirname(appRequire.resolve(nitroPackage))
  const nitroVersion = appRequire(nitroPackage).version
  const reactNative = appRequire('react-native/package.json').version
  const codegenPackage = appRequire.resolve('@react-native/codegen/package.json')
  const codegen = join(dirname(codegenPackage), 'lib/cli')
  const { android, platform, cpp } = oneNativeSources
  const source = join(android, 'services')
  const viewSpecs = ['OneNativeReservedRegionsProvider', 'OneKotlinHost'].map((name) =>
    join(platform, 'specs', name + 'NativeComponent.native.ts'),
  )
  const kotlin = files(join(source, 'kotlin'), /\.kt$/)
  const sharedCpp = files(cpp, /\.(?:cpp|hpp)$/)
  const services = [
    ...kotlin,
    ...sharedCpp.filter(({ file }) => file.endsWith('.cpp')),
  ].flatMap(({ file }) => {
    const name = hybridName(file)
    if (!name || omittedServices?.has(name)) return []
    const spec = join(platform, 'specs', name + '.nitro.ts')
    const language: 'kotlin' | 'c++' = file.endsWith('.kt') ? 'kotlin' : 'c++'
    const androidLanguage = /android:\s*['"](kotlin|c\+\+)['"]/.exec(
      readFileSync(spec, 'utf8'),
    )?.[1]
    if (language === 'c++' && !androidLanguage) return []
    if (androidLanguage !== language)
      throw new Error('Android implementation does not match ' + spec)
    return [{ name, spec, language }]
  })
  const serviceNames = new Set(services.map(({ name }) => name))
  const selected = ({ file }: { file: string }) => {
    if (file === 'dev/onejs/store/PlayBilling.kt') return serviceNames.has('OnePurchases')
    const name = hybridName(file)
    return !name || serviceNames.has(name)
  }
  const specFiles = [...oneSpecFiles(services.map(({ spec }) => spec))]
  const kotlinFiles = [
    ...kotlin.filter(selected),
    ...files(join(android, 'module-api'), /\.kt$/),
    ...files(join(source, 'module-api'), /\.kt$/),
    ...androidEffectSources.map((path) => ({
      path,
      file: 'dev/onejs/onenative/' + basename(path),
    })),
    ...packages.flatMap((item) => item.kotlin),
  ]
  const cppSources = [
    ...sharedCpp.filter(selected),
    ...files(join(source, 'cpp'), /\.(?:cpp|hpp)$/),
  ]
  const resources = files(join(source, 'res'), /\.xml$/)
  const keyboardLicense = join(source, 'KEYBOARD-LICENSE.txt')
  const template = join(import.meta.dirname, 'services')
  const hash = createHash('sha256').update(
    JSON.stringify([
      abi,
      ndk,
      sdk,
      reactNative,
      nitroVersion,
      sqlite?.engine,
      sqlite?.includeDir,
    ]),
  )
  hashTree(hash, template)
  hashTree(hash, join(nitro, 'android'))
  hashTree(hash, join(nitro, 'cpp'))
  for (const path of [
    fileURLToPath(import.meta.url),
    nitroPromiseReceiverPatch,
    ...androidNitrogenInputs,
    join(ndk, 'source.properties'),
    codegenPackage,
    ...androidControlSources,
    ...viewSpecs,
    keyboardLicense,
    ...specFiles,
    ...packages.flatMap((item) => item.hashed),
  ]) {
    hashFileBytes(hash.update(basename(path)).update('\0'), path)
  }
  for (const { file, path } of [...resources, ...kotlinFiles, ...cppSources])
    hashFileBytes(hash.update(file).update('\0'), path)
  const built = await storedModule(
    'android-one-services',
    hash.digest('hex'),
    ['files'],
    async (cache) => {
      const project = mkdtempSync(join(cache, 'gradle-'))
      try {
        const library = join(project, 'services')
        mkdirSync(library, { recursive: true })
        for (const name of ['settings.gradle', 'build.gradle', 'gradle.properties']) {
          copyFileSync(join(template, name), join(project, name))
        }
        copyFileSync(
          join(template, 'service-library.gradle'),
          join(library, 'build.gradle'),
        )
        cpSync(join(template, 'android'), join(library, 'android'), { recursive: true })
        writeFileSync(
          join(library, 'android/Services.cpp'),
          [
            '#include <fbjni/fbjni.h>',
            '#include "OneAndroidServicesOnLoad.hpp"',
            ...packages.map((item) => `#include "${item.library}OnLoad.hpp"`),
            '',
            'extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {',
            '  return facebook::jni::initialize(vm, [] {',
            ...['one', ...packages.map((item) => item.namespace.join('::'))].map(
              (namespace) => `    margelo::nitro::${namespace}::registerAllNatives();`,
            ),
            '  });',
            '}',
            '',
          ].join('\n'),
        )
        writeFileSync(
          join(library, 'android/nitro-packages.cmake'),
          packages
            .map((item) =>
              [
                'target_sources(OneAndroidServices PRIVATE',
                ...item.sources
                  .filter((file) => file.endsWith('.cpp'))
                  .map((file) => '  ' + JSON.stringify(file)),
                ')',
                'target_include_directories(OneAndroidServices PRIVATE',
                ...item.includes.map((directory) => '  ' + JSON.stringify(directory)),
                ')',
                `target_compile_definitions(OneAndroidServices PRIVATE BUILDING_${item.library.toUpperCase()}_WITH_GENERATED_CMAKE_PROJECT)`,
                '',
              ].join('\n'),
            )
            .join(''),
        )
        const manifest = join(library, 'src/main')
        mkdirSync(manifest, { recursive: true })
        copyFileSync(
          join(template, 'AndroidManifest.xml'),
          join(manifest, 'AndroidManifest.xml'),
        )
        for (const { file, path } of resources) {
          const target = join(manifest, 'res', file)
          mkdirSync(dirname(target), { recursive: true })
          copyFileSync(path, target)
        }
        stageAndroidControlSources(library, join(manifest, 'java/controls'))
        copyFileSync(keyboardLicense, join(manifest, 'assets/one-keyboard-license.txt'))
        const viewSchema = join(library, 'view-schema.json')
        execFileSync(
          'node',
          [
            join(codegen, 'combine/combine-js-to-schema-cli.js'),
            '--platform',
            'native',
            viewSchema,
            ...viewSpecs,
          ],
          { stdio: 'inherit', windowsHide: true },
        )
        execFileSync(
          'node',
          [
            join(codegen, 'generators/generate-all.js'),
            viewSchema,
            'OneViews',
            join(library, 'views'),
            'dev.onejs.onenative',
          ],
          { stdio: 'inherit', windowsHide: true },
        )
        for (const { path, file } of kotlinFiles) {
          const target = join(manifest, 'java', file)
          mkdirSync(dirname(target), { recursive: true })
          linkFile(path, target, process.platform)
        }
        for (const { path, file } of cppSources) {
          const target = join(library, 'cpp', file)
          mkdirSync(dirname(target), { recursive: true })
          linkFile(path, target, process.platform)
        }
        generateAndroidNitro(
          library,
          nitro,
          specFiles,
          'OneAndroidServices',
          Object.fromEntries(
            services.map(({ name, language }) => [
              name,
              { android: { language, implementationClassName: 'Hybrid' + name } },
            ]),
          ),
        )
        for (const directory of ['android', 'cpp']) {
          cpSync(join(nitro, directory), join(project, 'nitro', directory), {
            recursive: true,
          })
        }
        if (nitroVersion === '0.37.1') {
          // nitro 0.37.2 binds the promise constructor when returning settled promises.
          applyPatchFile(nitroPromiseReceiverPatch, join(project, 'nitro'))
        }
        const [java, ...gradle] = await androidServicesGradle()
        execFileSync(
          java,
          [
            ...gradle,
            '--max-workers',
            process.env.TM_EXEC_CPU_CORES ?? '8',
            '-p',
            project,
            '-PreactNativeArchitectures=' + abi,
            '-PoneAndroidNdk=' + basename(ndk),
            '-PoneReactNativeVersion=' + reactNative,
            '-PoneAndroidServices=' + [...serviceNames].join(','),
            ...(sqlite
              ? [
                  '-PoneSQLiteObject=' + sqlite.engine,
                  '-PoneSQLiteHeaders=' + sqlite.includeDir,
                ]
              : []),
            '-Pandroid.aapt2FromMavenOverride=' + androidBuildTools(sdk).aapt2,
            ':services:stageRuntime',
          ],
          { stdio: 'inherit', windowsHide: true },
        )
        const artifacts = join(project, 'build/apk-inputs')
        const files = readdirSync(artifacts).sort()
        for (const file of files) renameSync(join(artifacts, file), join(cache, file))
        return { files }
      } finally {
        await removeRetrying(project, { force: true, recursive: true })
      }
    },
  )
  const archives = join(inputs, 'one-services')
  mkdirSync(archives, { recursive: true })
  const artifacts = new Set(built.files)
  for (const file of readdirSync(archives)) {
    if (!artifacts.has(file)) rmSync(join(archives, file))
  }
  for (const file of built.files) {
    copyFileSync(
      join(built.directory, file),
      join(archives, file),
      constants.COPYFILE_FICLONE,
    )
  }
  const libraries = join(inputs, 'lib', abi)
  mkdirSync(libraries, { recursive: true })
  const react = join(archives, 'react-android-' + reactNative + '-release.aar')
  const nitroArchive = join(archives, 'react-native-nitro-modules-release.aar')
  for (const [file, archive] of [
    ['libjsi.so', react],
    ['libc++_shared.so', react],
    ['libNitroModules.so', nitroArchive],
    ['libOneAndroidServices.so', join(archives, 'services-release.aar')],
  ]) {
    using packed = readZipFile(archive)
    writeFileSync(join(libraries, file), readZipEntry(packed, 'jni/' + abi + '/' + file))
  }
}
