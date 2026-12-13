import { existsSync, readdirSync, realpathSync } from 'node:fs'
import { basename, extname, join, resolve } from 'node:path'
import { loadOneOptions } from '@one/bundler/project-options'
import { androidModuleInputs } from '../../../one-native-engine/src/androidModuleInputs'
import { androidPushConfig } from '../../../one-v3/src/build/android/androidAppShell'
import { androidKotlinSourceFiles } from '../../../one-v3/src/build/android/androidKotlinRoutes'
import { androidCredentialArchives, androidEffectArchives } from './archive-inputs'
import {
  androidAppNativeSources,
  androidHostJavaSources,
  androidNoNativeSources,
  packageAndroidHost,
} from './host-apk'
import {
  androidModuleArchiveDirectory,
  buildAndroidKotlinSources,
} from './native-sources'
import { androidServiceLibraries, firebaseMessaging, genaiPrompt } from './service-inputs'

const args = process.argv.slice(2)
const unsigned = args.includes('--unsigned')
const [app, inputs, activity, apk, ...javaInputs] = args.filter(
  (arg) => arg !== '--unsigned',
)
if (!app || !inputs || !activity || !apk)
  throw new Error(
    'usage: android/build.ts <app> <native-inputs> <activity-class> <output.apk> [--unsigned] [Java sources, JARs and AARs...]',
  )

const root = resolve(app)
const options = await loadOneOptions(root)
const manifest = options.native && options.native.app
if (!manifest) throw new Error('configure native.app in one.config.ts')
const output = resolve(apk)
const sources: string[] = []
const jars: string[] = []
const archives: string[] = []
const oneActivity = activity === 'dev.peach.core.PeachOneActivity'
const reactActivity = oneActivity || activity === 'dev.peach.core.PeachReactActivity'
const peachActivity = activity === 'dev.peach.core.PeachActivity' || reactActivity
const plainPush =
  activity === 'dev.peach.core.PeachActivity' && !!androidPushConfig(manifest)
const languageModel =
  activity === 'dev.peach.core.PeachActivity' && manifest.android?.languageModel === true
if (options.native && !options.native.reactNative && reactActivity)
  throw new Error(`${activity} requires native.reactNative: true`)
const kotlinSources = await androidKotlinSourceFiles(root, options)
const serviceArchives = join(inputs, 'one-services')
const sourceArchives = join(inputs, 'one-native-sources')
const appModules = androidModuleInputs(root, options)
const moduleArchives = join(inputs, androidModuleArchiveDirectory)
// a standalone PeachActivity host compiles app modules and Kotlin routes together
const standaloneKotlin =
  activity === 'dev.peach.core.PeachActivity' &&
  Boolean(appModules || kotlinSources.length)
if (
  (appModules || (kotlinSources.length && !oneActivity)) &&
  activity !== 'dev.peach.core.PeachActivity'
) {
  throw new Error(
    'native.androidModules and Kotlin source routes require dev.peach.core.PeachActivity',
  )
}
if (standaloneKotlin && !existsSync(moduleArchives)) {
  throw new Error(
    'Build the app modules with android/link-host.ts --app-modules before packaging',
  )
}
if (oneActivity && kotlinSources.length && !existsSync(sourceArchives))
  throw new Error(
    'Build the Kotlin sources with android/link-host.ts --one-services before packaging',
  )
if (peachActivity && !oneActivity && !standaloneKotlin) {
  await buildAndroidKotlinSources({
    app: root,
    sources: [],
    inputs,
    ndk: process.env.ANDROID_NDK_ROOT ?? '27.1.12297006',
    appModules: { sources: [], archives: [], maven: [] },
  })
}
const nativeArchives = [
  ...(oneActivity ? [serviceArchives] : []),
  ...(oneActivity && kotlinSources.length ? [sourceArchives] : []),
  ...(peachActivity && !oneActivity ? [moduleArchives] : []),
].flatMap((directory) =>
  readdirSync(directory)
    .sort()
    .map((file) => join(directory, file)),
)
for (const input of [...nativeArchives, ...javaInputs]) {
  const file = realpathSync(input)
  if (extname(file) === '.jar') jars.push(file)
  else if (extname(file) === '.aar') archives.push(file)
  else sources.push(file)
}
if (peachActivity) {
  if (!oneActivity) archives.push(...(await androidEffectArchives()))
  if (oneActivity) archives.push(...(await androidCredentialArchives(false)))
  const services = [
    ...(plainPush ? [firebaseMessaging] : []),
    ...(languageModel ? [genaiPrompt] : []),
  ]
  if (services.length) {
    const libraries = await androidServiceLibraries(services, [...archives, ...jars])
    if (libraries.some((file) => /^guava-\d.*\.jar$/.test(basename(file)))) {
      const standaloneFuture = jars.findIndex(
        (file) => basename(file) === 'listenablefuture-1.0.jar',
      )
      if (standaloneFuture !== -1) jars.splice(standaloneFuture, 1)
    }
    for (const file of libraries) {
      if (extname(file) === '.aar') archives.push(file)
      else if (extname(file) === '.jar') jars.push(file)
    }
  }
  for (const path of androidHostJavaSources({
    oneActivity,
    reactActivity,
    plainPush,
    languageModel,
  })) {
    if (!sources.includes(path)) sources.push(path)
  }
}
console.log(
  await packageAndroidHost({
    manifest,
    root,
    inputs: resolve(inputs),
    activity,
    reactActivity,
    nativeSources: !peachActivity
      ? undefined
      : standaloneKotlin
        ? androidAppNativeSources
        : androidNoNativeSources,
    output,
    unsigned,
    java: sources,
    jars,
    archives,
    ...(oneActivity ? { excludeNativeLibraries: ['libhermestooling.so'] } : {}),
  }),
)
