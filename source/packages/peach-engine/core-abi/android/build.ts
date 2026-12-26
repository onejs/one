import { existsSync, readdirSync, realpathSync } from 'node:fs'
import { extname, join, resolve } from 'node:path'
import { loadOneOptions } from '@one/bundler/project-options'
import { readAndroidModulesPlan } from '../../../one-native-engine/src/androidModuleInputs'
import { androidKotlinSourceFiles } from '../../../one-v3/src/build/android/androidKotlinRoutes'
import { androidCredentialArchives, androidEffectArchives } from './archive-inputs'
import {
  androidAppNativeSources,
  androidConfiguredServices,
  androidHostJavaSources,
  androidLinkedServices,
  androidNoNativeSources,
  androidLinkedArchives,
  packageAndroidHost,
} from './host-apk'
import {
  androidModuleArchiveDirectory,
  buildAndroidKotlinSources,
} from './native-sources'
import { androidBunNdk } from './sdk'
import { resolveAndroidServices } from './service-inputs'

const args = process.argv.slice(2)
const unsigned = args.includes('--unsigned')
const omitted = new Set(
  args.filter((arg) => arg.startsWith('--omit=')).map((arg) => arg.slice(7)),
)
const [app, inputs, activity, apk, ...javaInputs] = args.filter(
  (arg) => arg !== '--unsigned' && !arg.startsWith('--omit='),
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
const plain = activity === 'dev.peach.core.PeachActivity'
const configured = androidConfiguredServices(manifest)
const linked = {
  billing: !reactActivity && !omitted.has('OnePurchases'),
  review: !reactActivity && !omitted.has('OneStoreReview'),
  camera: !omitted.has('media'),
  video: !omitted.has('video'),
  push: plain && configured.push,
  languageModel: plain && configured.languageModel,
  maps: plain && configured.maps,
  integrity: plain && configured.integrity,
}
const peachActivity = plain || reactActivity
if (options.native && !options.native.reactNative && reactActivity)
  throw new Error(`${activity} requires native.reactNative: true`)
const appModules = readAndroidModulesPlan(resolve(inputs))
const kotlinSources = oneActivity
  ? (appModules?.sources ?? (await androidKotlinSourceFiles(root, options)))
  : []
const serviceArchives = join(inputs, 'one-services')
const sourceArchives = join(inputs, 'one-native-sources')
const moduleArchives = join(inputs, androidModuleArchiveDirectory)
// a standalone PeachActivity host compiles app modules and Kotlin routes together
const standaloneKotlin =
  activity === 'dev.peach.core.PeachActivity' && Boolean(appModules)
if (
  appModules &&
  (appModules.maven.length || appModules.archives.length) &&
  activity !== 'dev.peach.core.PeachActivity'
) {
  throw new Error(
    'Android Maven and archive dependencies in one.android.json require dev.peach.core.PeachActivity',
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
    imported: [],
    inputs,
    ndk: process.env.ANDROID_NDK_ROOT ?? androidBunNdk,
    appModules: { sources: [], imported: [], archives: [], maven: [] },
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
  // a service library may need one an unlinked feature leaves out
  const { libraries } = await resolveAndroidServices(
    androidLinkedServices
      .filter((service) => linked[service.name])
      .map((service) => service.library),
    [...(reactActivity ? archives : androidLinkedArchives(archives, linked)), ...jars],
  )
  jars.length = 0
  archives.length = 0
  for (const file of libraries) (extname(file) === '.jar' ? jars : archives).push(file)
  for (const path of androidHostJavaSources({
    oneActivity,
    reactActivity,
    linked,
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
        ? androidAppNativeSources(linked)
        : androidNoNativeSources(linked),
    output,
    unsigned,
    java: sources,
    jars,
    archives: peachActivity ? archives : androidLinkedArchives(archives, linked),
    ...(oneActivity ? { excludeNativeLibraries: ['libhermestooling.so'] } : {}),
  }),
)
