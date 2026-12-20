import { execFileSync, spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { homedir } from 'node:os'
import { basename, dirname, join } from 'node:path'
import { nitroPromiseReceiverPatch } from '../native/nitro-build'
import { compileAndroidObjects } from './compile-objects'

// the Gradle, Android Gradle plugin and Kotlin that React Native 0.88 builds with; its
// Gradle plugin's Kotlin cannot read later Gradle APIs. Gradle is fetched once per machine
const gradleVersion = '9.4.1'
const gradleSha256 = '2ab2958f2a1e51120c326cad6f385153bb11ee93b3c216c5fccebfdfbb7ec6cb'

const pendingGradle = new Map<string, Promise<string>>()

// the services build's Android Gradle plugin needs Gradle 9.5, newer than the
// version React Native's Kotlin plugin builds with
export const servicesGradleVersion = '9.5.0'
export const androidServicesGradle = () =>
  androidGradle(
    servicesGradleVersion,
    '553c78f50dafcd54d65b9a444649057857469edf836431389695608536d6b746',
  )

export function androidGradle(version = gradleVersion, sha256 = gradleSha256) {
  const key = `${version}:${sha256}`
  const inflight = pendingGradle.get(key)
  if (inflight) return inflight
  const promise = (async () => {
    const cache = join(process.env.ONE_HOME || join(homedir(), '.one'), 'native/gradle')
    const home = join(cache, 'gradle-' + version)
    const gradle = join(home, 'bin/gradle')
    if (existsSync(gradle)) return gradle
    const name = `gradle-${version}-bin.zip`
    const response = await fetch('https://services.gradle.org/distributions/' + name)
    if (!response.ok) throw new Error(`Could not download ${name}: ${response.status}`)
    const bytes = Buffer.from(await response.arrayBuffer())
    if (createHash('sha256').update(bytes).digest('hex') !== sha256)
      throw new Error(name + ' failed its checksum')
    mkdirSync(cache, { recursive: true })
    const staging = mkdtempSync(join(cache, '.gradle-'))
    try {
      writeFileSync(join(staging, name), bytes)
      execFileSync('unzip', ['-q', join(staging, name), '-d', staging], {
        stdio: 'inherit',
      })
      try {
        renameSync(join(staging, 'gradle-' + version), home)
      } catch (error) {
        if (!existsSync(gradle)) throw error
      }
    } finally {
      rmSync(staging, { recursive: true, force: true })
    }
    return gradle
  })().finally(() => {
    pendingGradle.delete(key)
  })
  pendingGradle.set(key, promise)
  return promise
}

function androidLibrary(root: string) {
  const config: unknown = JSON.parse(readFileSync(join(root, 'nitro.json'), 'utf8'))
  const android =
    config && typeof config === 'object' && 'android' in config ? config.android : null
  const library =
    android && typeof android === 'object' && 'androidCxxLibName' in android
      ? android.androidCxxLibName
      : null
  if (typeof library !== 'string' || !/^[A-Za-z_]\w*$/.test(library))
    throw new Error('invalid android androidCxxLibName in ' + join(root, 'nitro.json'))
  return library
}

// each Nitro package's own android project builds with Gradle as React Native's
// autolinking builds it: its CMake against react-native-nitro-modules' prefab, its
// Kotlin, and its Maven dependencies. outputs stay outside node_modules.
export async function buildAndroidNitroPackages({
  app,
  roots,
  nitro,
  reactNative,
  abi,
  ndk,
  work,
}: {
  // the app whose node_modules the Gradle build reads, as from <app>/android
  app: string
  roots: readonly string[]
  nitro: string
  reactNative: string
  abi: string
  ndk: string
  work: string
}) {
  // React Native's Gradle plugin finds node_modules beside the Gradle root
  const cores = process.env.TM_EXEC_CPU_CORES ?? '8'
  const processors = '-XX:ActiveProcessorCount=' + cores
  const layout = join(work, 'nitro-gradle')
  const project = join(layout, 'android')
  rmSync(layout, { recursive: true, force: true })
  mkdirSync(project, { recursive: true })
  symlinkSync(join(app, 'node_modules'), join(layout, 'node_modules'))
  writeFileSync(
    join(project, 'gradle.properties'),
    'android.useAndroidX=true\nandroid.newDsl=false\nandroid.builtInKotlin=false\norg.gradle.jvmargs=-Xmx3g\n',
  )
  for (const directory of ['android', 'cpp'])
    cpSync(join(nitro, directory), join(project, 'nitro', directory), { recursive: true })
  // nitro 0.37.2 binds the promise constructor when returning settled promises.
  execFileSync(
    'patch',
    ['--batch', '--forward', '--fuzz=0', '-p1', '--input', nitroPromiseReceiverPatch],
    { cwd: join(project, 'nitro'), stdio: 'inherit' },
  )
  const packages = roots.map((root) => {
    const library = androidLibrary(root)
    return { root, project: 'nitro-package-' + library, library }
  })
  // packages that apply com.facebook.react get it as a React Native app does, from
  // the @react-native/gradle-plugin their react-native peer installs
  const reactPlugin = roots
    .map((root) => {
      try {
        return dirname(
          createRequire(join(root, 'package.json')).resolve(
            '@react-native/gradle-plugin/package.json',
          ),
        )
      } catch {
        return null
      }
    })
    .find((path) => path !== null)
  // included builds own their Kotlin outputs outside the root project's build directory.
  if (reactPlugin) {
    cpSync(reactPlugin, join(project, 'gradle-plugin'), {
      recursive: true,
      filter: (path) => !['build', '.gradle', '.kotlin'].includes(basename(path)),
    })
  }
  writeFileSync(
    join(project, 'settings.gradle'),
    [
      'dependencyResolutionManagement { repositories { google(); mavenCentral() } }',
      ...(reactPlugin ? ["includeBuild('gradle-plugin')"] : []),
      "rootProject.name = 'OneNitroPackages'",
      "include ':react-native-nitro-modules'",
      "project(':react-native-nitro-modules').projectDir = file('nitro/android')",
      ...packages.flatMap(({ root, project }) => [
        `include ':${project}'`,
        `project(':${project}').projectDir = file(${JSON.stringify(join(root, 'android'))})`,
      ]),
      '',
    ].join('\n'),
  )
  writeFileSync(
    join(project, 'build.gradle'),
    `buildscript {
    repositories { google(); mavenCentral() }
    dependencies {
        classpath 'com.android.tools.build:gradle:9.2.1'
        classpath 'org.jetbrains.kotlin:kotlin-gradle-plugin:2.2.0'${reactPlugin ? "\n        classpath 'com.facebook.react:react-native-gradle-plugin'" : ''}
    }
}
ext {
    ndkVersion = '${basename(ndk)}'
    compileSdkVersion = 37
    targetSdkVersion = 37
    minSdkVersion = 24
}
subprojects {
    layout.buildDirectory = rootProject.layout.buildDirectory.dir(project.name)
    plugins.withId('com.android.library') {
        android.defaultConfig.externalNativeBuild.cmake.arguments.addAll([
            '-DCMAKE_JOB_POOLS=one_native=${cores}',
            '-DCMAKE_JOB_POOL_COMPILE=one_native',
            '-DCMAKE_JOB_POOL_LINK=one_native'
        ])
        android.externalNativeBuild.cmake.buildStagingDirectory =
            rootProject.layout.buildDirectory.dir(project.name + '-cxx').get().asFile
    }
    repositories { google(); mavenCentral() }
    // Kotlin targets the JVM each project's own Java compiles for
    plugins.withId('org.jetbrains.kotlin.android') {
        afterEvaluate {
            def target = android.compileOptions.targetCompatibility.toString()
            tasks.withType(org.jetbrains.kotlin.gradle.tasks.KotlinCompile).configureEach {
                compilerOptions.jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.fromTarget(target))
            }
        }
    }
    // the react-android the runtime's Nitro add-on links, as React Native's plugin pins it
    configurations.configureEach {
        resolutionStrategy.eachDependency { details ->
            if (details.requested.group == 'com.facebook.react' &&
                    details.requested.name in ['react-native', 'react-android'])
                details.useTarget('com.facebook.react:react-android:${reactNative}')
        }
    }
}
tasks.register('stageNitroPackages', Sync) {
    def libraries = [':react-native-nitro-modules', ${packages.map(({ project }) => `':${project}'`).join(', ')}]
    dependsOn libraries.collect { it + ':assembleRelease' }
    into layout.buildDirectory.dir('nitro-inputs')
    libraries.each { path ->
        def library = project(path)
        from(library.configurations.releaseRuntimeClasspath.incoming.artifactView {
            componentFilter { id -> id instanceof org.gradle.api.artifacts.component.ModuleComponentIdentifier }
        }.files)
        from(library.layout.buildDirectory.dir('outputs/aar')) { include '*-release.aar' }
    }
}
`,
  )
  const gradle = await androidGradle()
  await new Promise<void>((resolveRun, rejectRun) => {
    const child = spawn(
      gradle,
      [
        '--no-daemon',
        '--no-parallel',
        '--max-workers=1',
        '-Dorg.gradle.jvmargs=-Xmx3g ' + processors,
        '-Pkotlin.daemon.jvmargs=' + processors,
        '-p',
        project,
        '-PreactNativeArchitectures=' + abi,
        ':stageNitroPackages',
      ],
      { stdio: 'inherit' },
    )
    child.on('error', rejectRun)
    child.on('close', (code) => {
      if (code === 0) resolveRun()
      else rejectRun(new Error(`gradle :stageNitroPackages exited ${code ?? 'null'}`))
    })
  })
  const inputs = join(project, 'build/nitro-inputs')
  const files = readdirSync(inputs)
    .sort()
    .map((file) => join(inputs, file))
  return { files, libraries: packages.map(({ library }) => library) }
}

export const nitroActivity = 'dev.onejs.nitro.OneNitroActivity'

// loads each package's library, whose JNI_OnLoad registers its hybrid objects,
// after handing Nitro's Kotlin side the application context it reads
export function nitroActivitySource(directory: string, libraries: readonly string[]) {
  const source = join(directory, 'dev/onejs/nitro/OneNitroActivity.java')
  mkdirSync(join(directory, 'dev/onejs/nitro'), { recursive: true })
  writeFileSync(
    source,
    `package dev.onejs.nitro;

import android.os.Bundle;
import com.facebook.react.bridge.BridgeReactContext;
import com.facebook.soloader.nativeloader.NativeLoader;
import com.facebook.soloader.nativeloader.SystemDelegate;
import com.margelo.nitro.NitroModules;

public final class OneNitroActivity extends dev.peach.core.PeachActivity {
  @Override protected void onCreate(Bundle state) {
    // fbjni loads its library through NativeLoader
    if (!NativeLoader.isInitialized()) NativeLoader.init(new SystemDelegate());
    if (NitroModules.getApplicationContext() == null)
      NitroModules.setApplicationContext(new BridgeReactContext(getApplicationContext()));
    System.loadLibrary("peachnitro");
${libraries.map((library) => `    System.loadLibrary(${JSON.stringify(library)});`).join('\n')}
    super.onCreate(state);
  }
}
`,
  )
  return source
}

// the Nitro half of the host, loaded by apps that import Nitro packages. it registers
// with libpeach through peach_android_set_nitro and shares the app's libNitroModules.
export async function linkAndroidNitroAddon({
  compiler,
  nitroFlags,
  reactModules,
  jscHeaders,
  embedHeaders,
  libraries,
  output,
}: {
  compiler: string
  nitroFlags: string[]
  reactModules?: { archives: string[]; abi: string }
  jscHeaders: string
  embedHeaders: string
  // holds libpeach, libbun, libNitroModules and libjsi to link against
  libraries: string
  output: string
}) {
  const work = mkdtempSync(join(dirname(output), '.nitro-addon-'))
  try {
    const sources = [
      join(import.meta.dirname, 'PeachNitro.cpp'),
      join(import.meta.dirname, 'PeachAdaptive.cpp'),
      join(import.meta.dirname, '../native/jsi/JscRuntime.cpp'),
    ]
    const flags = nitroFlags.filter((flag) => !flag.endsWith('.o'))
    const linked: string[] = []
    if (reactModules) {
      flags.push('-DPEACH_ANDROID_REACT_MODULES')
      for (const [name, prefix] of [
        ['reactnative', 'react-android-'],
        ['fbjni', 'fbjni-'],
      ] as const) {
        const archive = reactModules.archives.find(
          (path) => basename(path).startsWith(prefix) && path.endsWith('.aar'),
        )
        if (!archive) throw new Error('React Native did not resolve ' + prefix + '*.aar')
        const headers = 'prefab/modules/' + name + '/include'
        const binaries = 'jni/' + reactModules.abi
        execFileSync('unzip', [
          '-q',
          archive,
          headers + '/*',
          binaries + '/lib' + name + '.so',
          '-d',
          work,
        ])
        flags.push('-I', join(work, headers))
        linked.push(join(work, binaries, 'lib' + name + '.so'))
      }
    }
    const objects = sources.map((source, index) => join(work, `${index}.o`))
    await compileAndroidObjects(
      sources.map((source, index) => ({
        compiler,
        args: [
          '-std=c++20',
          '-fPIC',
          '-O2',
          '-I',
          jscHeaders,
          '-I',
          embedHeaders,
          ...flags,
          '-c',
          source,
          '-o',
          objects[index]!,
        ],
      })),
    )
    execFileSync(compiler, [
      '-shared',
      '-fPIC',
      '-Wl,--no-undefined',
      '-Wl,--gc-sections',
      '-Wl,--strip-all',
      '-Wl,-z,max-page-size=16384',
      '-Wl,-soname,libpeachnitro.so',
      ...objects,
      ...nitroFlags.filter((flag) => flag.endsWith('.o')),
      '-L' + libraries,
      '-lpeach',
      '-lbun',
      '-lNitroModules',
      '-ljsi',
      ...linked,
      '-llog',
      '-landroid',
      '-o',
      output,
    ])
  } finally {
    rmSync(work, { recursive: true, force: true })
  }
}
