import { execFileSync } from 'node:child_process'
import {
  copyFileSync,
  cpSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join } from 'node:path'
import { nativeAppInput } from '@one/native-engine/app-input'
import { writeNativeAssets } from '../../../one-native-engine/src/nativeAssets'
import * as iosShell from '../../../one-v3/src/build/ios/iosAppShell'
import { iosBundleImages } from '../../../one-v3/src/build/ios/iosPurposeStrings'
import { iosAppFonts } from '../build/app-inputs'
import { prepareBunProgram } from '../closure/bun-program'
import { triangleShader } from './shaders'
import type { generateIOSApp } from '../../../one-v3/src/build/iosApp'
import type { OneNativeApp } from '@one/bundler/project-options'
import type { bundleCoreApp } from '@one/native-engine/bundle-app'

export function prepareIOSDevProgram({
  engineObject,
  compiler,
  sdk,
  output,
  globals,
  inspect = false,
}: {
  engineObject: string
  compiler: string
  sdk: 'iphoneos' | 'iphonesimulator'
  output: string
  globals: string
  inspect?: boolean
}) {
  const entry = join(output, 'source-entry.js')
  const worker = join(output, 'one-background-dev-worker.ts')
  copyFileSync(
    nativeAppInput(join(import.meta.dirname, 'one-background-dev-worker.ts')),
    worker,
  )
  const debuggerSetup = inspect
    ? "import { open, url } from 'node:inspector'\nopen(0, '127.0.0.1')\nconsole.log('ONE DEBUGGER ENDPOINT', url())\n"
    : ''
  writeFileSync(entry, debuggerSetup + 'import ' + JSON.stringify(globals) + '\n')
  return prepareBunProgram({
    engineObject,
    compiler,
    sdk,
    aot: !inspect,
    entry,
    define: {},
    workerEntries: [worker],
    work: join(output, 'bun-program'),
  })
}

export function prepareIOSAppProgram({
  aot,
  compiler,
  engineObject,
  output,
  sdk,
  define,
}: {
  aot: NonNullable<Awaited<ReturnType<typeof bundleCoreApp>>['aot']>
  compiler: string
  engineObject: string
  output: string
  sdk: 'iphoneos' | 'iphonesimulator'
  define?: Record<string, string>
}) {
  return prepareBunProgram({
    engineObject,
    compiler,
    sdk,
    aot: true,
    entry: aot.entry,
    define: { ...aot.graph.define, ...define },
    tsconfig: join(output, 'aot/tsconfig.json'),
    workerEntries: aot.workerEntries,
    work: join(output, 'bun-program'),
    cacheSources: join(output, 'aot/node_modules/one-native-aot'),
  })
}

export async function finishIOSApp({
  bundle,
  binary,
  target,
  output,
  sdk,
  sdkPath,
  iosDeploymentTarget,
  manifest,
  oneApp,
  widgetSources,
  headless,
  intentPackages,
  devURL,
  react,
  compiled,
  bunProgram,
  hostProjectRoot,
  artwork,
  guestFramework,
  deferredFrameworks = [],
  font,
  resources: appResources,
  replaceResources,
  domAssets,
  nativeAssets,
  aot,
  moduleContract,
  linksWebGPU = true,
  linkKey,
}: {
  bundle: string
  binary: string
  target?: string
  output: string
  sdk: 'iphoneos' | 'iphonesimulator'
  sdkPath: string
  iosDeploymentTarget: string
  manifest?: OneNativeApp
  oneApp?: Awaited<ReturnType<typeof generateIOSApp>>
  widgetSources?: ReturnType<typeof iosShell.prepareIOSWidgetSources>
  headless?: ReturnType<typeof iosShell.prepareIOSHeadlessServices>
  intentPackages?: ReturnType<typeof iosShell.prepareIOSAppIntentPackages>
  devURL: URL | null
  react: boolean
  compiled: boolean
  bunProgram: ReturnType<typeof prepareBunProgram> | null
  hostProjectRoot: string
  artwork: Awaited<ReturnType<typeof iosShell.buildIOSArtwork>>
  guestFramework?: string
  deferredFrameworks?: string[]
  font?: string
  resources: string[]
  replaceResources: readonly string[]
  domAssets?: Awaited<ReturnType<typeof bundleCoreApp>>['domAssets']
  nativeAssets?: Awaited<ReturnType<typeof bundleCoreApp>>['nativeAssets']
  aot?: Awaited<ReturnType<typeof bundleCoreApp>>['aot']
  moduleContract?: string
  linksWebGPU?: boolean
  linkKey?: string
}) {
  let compiledFrames: ReturnType<NonNullable<typeof bunProgram>['stamp']>
  let imageUUID: string | undefined
  if (react) {
    if (linksWebGPU) writeFileSync(join(bundle, 'triangle.wgsl'), triangleShader)
    else rmSync(join(bundle, 'triangle.wgsl'), { force: true })
    if (devURL) writeFileSync(join(bundle, 'app.js'), '')
    if (bunProgram) {
      if (target) compiledFrames = bunProgram.stamp(target)
      if (compiled) writeFileSync(join(bundle, 'app.js'), '/*bun-compiled-entry*/')
    }
    mkdirSync(join(bundle, 'Frameworks'), { recursive: true })
    iosShell.installIOSAppFramework({
      source: guestFramework,
      name: 'PeachNative.framework',
      bundle,
      output,
    })
    iosShell.installIOSAppDeferredFrameworks(deferredFrameworks, bundle, output)
    for (const framework of ['Bun', 'BunCompat']) {
      rmSync(join(bundle, 'Frameworks', framework + '.framework'), {
        recursive: true,
        force: true,
      })
    }
  }
  if (font) copyFileSync(font, join(bundle, 'font.ttf'))
  for (const resource of replaceResources)
    rmSync(join(bundle, resource), { recursive: true, force: true })
  for (const resource of appResources)
    cpSync(resource, join(bundle, basename(resource)), { recursive: true })
  const domDirectory = join(bundle, 'one-dom')
  rmSync(domDirectory, { recursive: true, force: true })
  for (const [name, content] of domAssets ?? []) {
    const path = join(domDirectory, name)
    mkdirSync(dirname(path), { recursive: true })
    writeFileSync(path, Buffer.from(await content.arrayBuffer()))
  }
  writeNativeAssets(bundle, nativeAssets)
  const fontFiles = iosShell.installIOSAppResources({
    app: manifest,
    expoFonts: react ? iosAppFonts(hostProjectRoot, output) : [],
    root: hostProjectRoot,
    output,
    bundle,
    sdk,
  })
  const entitlements = iosShell.writeIOSAppMetadata({
    app: manifest,
    schemes: oneApp?.schemes,
    bundle,
    output,
    executable: basename(binary),
    sdk,
    deploymentTarget: iosDeploymentTarget,
    react,
    devURL,
    moduleContract,
    embeddedProgram: bunProgram?.program,
    images: iosBundleImages(bundle, target ?? binary),
    ...artwork,
    fontFiles,
  })
  iosShell.buildIOSWidgetExtension({
    app: manifest,
    bundle,
    sdk,
    sdkPath,
    deploymentTarget: iosDeploymentTarget,
    sources: widgetSources,
  })
  iosShell.buildIOSShareExtension({
    app: manifest,
    bundle,
    output,
    root: hostProjectRoot,
    sdk,
    sdkPath,
    deploymentTarget: iosDeploymentTarget,
  })
  iosShell.buildIOSAppIntentsMetadata({
    bundle,
    output,
    sdk,
    sdkPath,
    deploymentTarget: iosDeploymentTarget,
    intent: headless?.intent,
    packages: intentPackages,
  })
  if (target && compiled) {
    if (!compiledFrames || !aot) throw new Error('the iOS app has no compiled frames')
    const name = basename(bundle) + '.dSYM'
    const staging = mkdtempSync(join(output, 'dsym-'))
    try {
      const dsym = join(staging, name)
      execFileSync('xcrun', ['dsymutil', target, '-o', dsym], { stdio: 'inherit' })
      const uuids = execFileSync('xcrun', ['dwarfdump', '--uuid', target, dsym], {
        encoding: 'utf8',
      })
      const [image, symbols, ...extra] = uuids.match(/^UUID: [A-F0-9-]+/gim) ?? []
      if (!image || image !== symbols || extra.length)
        throw new Error(`iOS app dSYM UUID mismatch: ${uuids}`)
      imageUUID = image.slice('UUID: '.length)
      const debug = iosShell.iosAppDebugFiles(output, imageUUID)
      const maps = readFileSync(join(dirname(aot.entry), 'aot-source-maps.json'), 'utf8')
      writeFileSync(
        debug.maps,
        `{"imageUUID":${JSON.stringify(imageUUID)},"compiledFrames":${JSON.stringify(compiledFrames)},"maps":${maps}}\n`,
      )
      rmSync(debug.symbols, { recursive: true, force: true })
      renameSync(dsym, debug.symbols)
      execFileSync('xcrun', ['strip', '-S', '-x', target], { stdio: 'inherit' })
    } finally {
      rmSync(staging, { recursive: true, force: true })
    }
  }
  iosShell.signIOSApp({
    bundle,
    output,
    binary,
    linkedBinary: target,
    link: linkKey && imageUUID ? { key: linkKey, imageUUID } : undefined,
    entitlements: sdk === 'iphoneos' ? entitlements : undefined,
    simulatorIdentity:
      devURL && sdk === 'iphonesimulator' && !widgetSources
        ? (manifest?.ios?.bundleId ?? 'dev.peach.react-host')
        : undefined,
  })
}
