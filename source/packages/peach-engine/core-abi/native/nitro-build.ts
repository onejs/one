import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  mkdirSync,
  readdirSync,
  existsSync,
  writeFileSync,
  readFileSync,
  realpathSync,
  rmSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, join, relative, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { leavesFolder } from '@one/bundler/host-paths'
import {
  generateOneNitroBindings,
  linkOneNitroInput as link,
  nativeSQLiteLinkFlags,
  oneCppServiceInputs,
  oneSwiftServiceInputs,
  type OneSwiftImplementation,
} from '../../../one-native-engine/src/nitroInputs'
import { oneNativeSources, oneService } from '../../../one-native-engine/src/serviceGraph'
import { patchedSource } from '../build/unified-patch'
import { swiftPackageSources } from './one-service-inputs'
import type { LoadedOneProjectOptions } from '@one/bundler/project-options'

export const nitroPromiseReceiverPatch = fileURLToPath(
  new URL('./nitro-0.37.1-promise-receiver.patch', import.meta.url),
)

function generatedCppSources(directories: string[]) {
  return directories.flatMap((directory) =>
    readdirSync(directory)
      .filter((file) => file.endsWith('.cpp'))
      .map((file) => join(directory, file))
      .filter((file) => {
        if (!file.endsWith('SpecSwift.cpp')) return true
        const body = readFileSync(file, 'utf8')
          .replace(/\/\/[^\n]*|\/\*[\s\S]*?\*\//g, '')
          .replace(/^\s*#include[^\n]*$/gm, '')
          .replace(/namespace\s+[\w:]+\s*\{\s*\}/g, '')
          .trim()
        return body.length > 0
      }),
  )
}

export function nitroBuildInputs(
  repo: string,
  output: string,
  platform: 'ios' | 'macos' | 'linux',
  services: string[],
  sourcesRoot: Pick<
    typeof oneNativeSources,
    'apple' | 'cpp' | 'platform'
  > = oneNativeSources,
  includeReactNative = true,
  partitionServices = false,
) {
  const nitro = join(repo, 'node_modules/react-native-nitro-modules')
  const one = sourcesRoot.apple
  const includes = join(output, 'nitro-include')
  const headers = join(includes, 'NitroModules')
  mkdirSync(headers, { recursive: true })
  const directories = [
    'core',
    'entrypoint',
    'jsi',
    'platform',
    'prototype',
    'registry',
    'threading',
    'utils',
    'templates',
  ].map((name) => join(nitro, 'cpp', name))
  const nitroVersion = createRequire(join(nitro, 'package.json'))(
    './package.json',
  ).version
  const commonGlobals = join(nitro, 'cpp/utils/CommonGlobals.cpp')
  let promiseSource = commonGlobals
  const [major = 0, minor = 0, patchLevel = 0] = String(nitroVersion)
    .split(/[.-]/)
    .map(Number)
  // a newer nitro must fail this exact patch loudly instead of shipping without the receiver fix
  if (major > 0 || minor > 37 || (minor === 37 && patchLevel >= 1)) {
    promiseSource = join(output, 'NitroCommonGlobals.cpp')
    writeFileSync(
      promiseSource,
      patchedSource(
        nitroPromiseReceiverPatch,
        'cpp/utils/CommonGlobals.cpp',
        readFileSync(commonGlobals, 'utf8'),
      ),
    )
  }
  // linux implements nitro's platform half in core-abi/linux/NitroPlatform.cpp
  if (platform !== 'linux')
    directories.push(
      ...['platform', 'threading', 'core', 'utils'].map((name) =>
        join(nitro, 'ios', name),
      ),
    )
  const sources: string[] = []
  for (const directory of directories) {
    for (const file of readdirSync(directory)) {
      if (file.endsWith('.cpp')) {
        const source = join(directory, file)
        sources.push(source === commonGlobals ? promiseSource : source)
      }
      if (file.endsWith('.hpp') || file.endsWith('.h')) {
        const target = join(headers, file)
        link(join(directory, file), target)
      }
    }
  }
  sources.push(join(repo, 'node_modules/react-native/ReactCommon/jsi/jsi/jsi.cpp'))
  const cppServices = services.filter(
    (name) => oneService(name, sourcesRoot.platform).language === 'c++',
  )
  const serviceInputs = new Map<string, { sources: string[]; linkFlags: string[] }>()
  let linkFlags: string[] = []
  const groups = partitionServices
    ? cppServices.map((service) => [service])
    : [cppServices]
  for (const names of groups) {
    if (!names.length) continue
    const closure = oneCppServiceInputs(sourcesRoot, names)
    const files = [
      ...closure.sources,
      ...names.map((name) =>
        join(one, 'nitrogen/generated/shared/c++/Hybrid' + name + 'Spec.cpp'),
      ),
    ]
    const registry = join(
      output,
      'OneServiceRegistry-' +
        createHash('sha256').update(JSON.stringify(names)).digest('hex').slice(0, 12) +
        '.cpp',
    )
    writeFileSync(
      registry,
      '#include <NitroModules/HybridObjectRegistry.hpp>\n' +
        names.map((name) => '#include "Hybrid' + name + '.hpp"\n').join('') +
        '__attribute__((constructor)) static void registerOneServices() {\n' +
        names
          .map(
            (name) =>
              'margelo::nitro::HybridObjectRegistry::registerHybridObjectConstructor("' +
              name +
              '", [] { return std::make_shared<margelo::nitro::one::Hybrid' +
              name +
              '>(); });\n',
          )
          .join('') +
        '}\n',
    )
    files.push(registry)
    if (partitionServices)
      serviceInputs.set(names[0]!, {
        sources: files,
        linkFlags: closure.linkFlags,
      })
    else {
      sources.push(...files)
      linkFlags = closure.linkFlags
    }
  }
  const react = join(repo, 'node_modules/react-native/React')
  const reactHeaders = join(includes, 'React')
  mkdirSync(reactHeaders, { recursive: true })
  for (const folder of [
    'Base',
    'Fabric/Mounting/ComponentViews/InputAccessory',
    'Modules',
    'Views',
    '../Libraries/Text/TextInput',
    '../Libraries/Text/TextInput/Singleline',
    '../Libraries/Text/TextInput/Multiline',
    '../Libraries/Image',
    // react native libraries import these headers through React-Core
    ...(platform === 'ios' && includeReactNative ? ['CoreModules'] : []),
  ]) {
    for (const file of readdirSync(join(react, folder), {
      recursive: true,
      encoding: 'utf8',
    }).filter((name) => name.endsWith('.h'))) {
      link(join(react, folder, file), join(reactHeaders, basename(file)))
    }
  }
  writeFileSync(
    join(reactHeaders, 'module.modulemap'),
    'module React { header "RCTBridgeModule.h" header "RCTEventEmitter.h" header "RCTUtils.h" header "RCTReloadCommand.h" header "RCTRootView.h" export * }\n',
  )
  const deprecation = join(includes, 'RCTDeprecation')
  mkdirSync(deprecation, { recursive: true })
  link(
    join(
      repo,
      'node_modules/react-native/ReactApple/Libraries/RCTFoundation/RCTDeprecation/Exported/RCTDeprecation.h',
    ),
    join(deprecation, 'RCTDeprecation.h'),
  )
  if (platform === 'ios' && includeReactNative)
    sources.push(
      join(react, 'Modules/RCTEventEmitter.m'),
      join(react, 'Base/RCTCallableJSModules.m'),
      join(react, 'Base/RCTJSThread.m'),
      join(
        react,
        'Fabric/Mounting/ComponentViews/InputAccessory/RCTInputAccessoryContentView.mm',
      ),
      ...[
        'Singleline/RCTUITextField.mm',
        'Multiline/RCTUITextView.mm',
        'RCTBackedTextInputDelegateAdapter.mm',
      ].map((file) => join(react, '../Libraries/Text/TextInput', file)),
      ...[
        'RCTAnimatedImage.mm',
        'RCTDisplayWeakRefreshable.mm',
        'RCTUIImageViewAnimated.mm',
      ].map((file) => join(react, '../Libraries/Image', file)),
      ...[
        'RCTUtils.mm',
        'RCTUtilsUIOverride.m',
        'RCTAssert.m',
        'RCTLog.mm',
        'RCTRedBoxSetEnabled.m',
      ].map((file) => join(react, 'Base', file)),
      join(
        react,
        '../ReactCommon/runtimeexecutor/platform/ios/ReactCommon/RuntimeExecutorSyncUIThreadUtils.mm',
      ),
    )
  return {
    sources,
    serviceInputs,
    linkFlags,
    flags: [
      // nitro's sources reach <unordered_map> only through Apple libc++'s transitive includes
      ...(platform === 'linux'
        ? ['-include', 'unordered_map']
        : ['-x', 'objective-c++', '-fobjc-arc', '-fblocks']),
      '-fexceptions',
      '-frtti',
      '-DRCT_DEBUG=0',
      '-DRCT_DEV=0',
      '-DRCTLOG_ENABLED=0',
      '-DNS_BLOCK_ASSERTIONS=1',
      ...directories.map((directory) => '-I' + directory),
      '-I' + includes,
      '-I' + reactHeaders,
      '-I' + join(react, '../ReactCommon'),
      '-I' + join(react, '../ReactCommon/callinvoker'),
      '-I' + join(react, '../ReactCommon/react/nativemodule/core'),
      '-I' + join(react, '../ReactCommon/react/nativemodule/core/platform/ios'),
      '-I' + join(react, '../ReactCommon/yoga'),
      '-I' + join(react, '../ReactCommon/runtimeexecutor'),
      '-I' + join(react, '../ReactCommon/runtimeexecutor/platform/ios'),
      '-I' + join(repo, 'node_modules/react-native/ReactCommon/jsi'),
      '-I' + sourcesRoot.cpp,
      '-I' + join(one, 'cpp'),
      '-I' + join(one, 'nitrogen/generated/shared/c++'),
    ],
  }
}

export function nativePackageRoot(project: string, name: string) {
  return dirname(
    createRequire(join(project, 'package.json')).resolve(name + '/package.json'),
  )
}

export function sqliteBuildInputs(repo: string, includeReactNative: boolean) {
  const root = nativePackageRoot(repo, '@op-engineering/op-sqlite')
  const includeDir = join(root, 'cpp')
  return {
    sources: [
      ...(includeReactNative ? [join(root, 'ios/OPSQLite.mm')] : []),
      ...readdirSync(includeDir)
        .filter((name) => name.endsWith('.cpp'))
        .map((name) => join(includeDir, name)),
    ],
    includeDir,
    cSource: join(root, 'cpp/sqlite3.c'),
    flags: [
      '-std=c++23',
      '-O2',
      '-I' + includeDir,
      '-DSQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION=1',
      '-DHAVE_USLEEP=1',
      '-DSQLITE_ENABLE_LOCKING_STYLE=0',
    ],
  }
}

export function nitroSwiftInputs(
  repo: string,
  output: string,
  services: string[],
  sdk: string,
  sourcesRoot: Pick<typeof oneNativeSources, 'apple' | 'cpp' | 'platform'>,
  updatesLauncher: string,
  includeReactNative: boolean,
  platformImplementations: ReadonlyMap<string, OneSwiftImplementation> = new Map(),
) {
  const input = join(output, 'nitro-services')
  const generated = join(input, 'generated')
  // runner-toolchain-platform: darwin
  const sdkPath = spawnSync('xcrun', ['--sdk', sdk, '--show-sdk-path'], {
    encoding: 'utf8',
    windowsHide: true,
  })
  if (sdkPath.status !== 0) throw new Error(sdkPath.stderr)
  const nativeInputs = nitroBuildInputs(
    repo,
    output,
    sdk === 'macosx' ? 'macos' : 'ios',
    services,
    sourcesRoot,
    includeReactNative,
  )
  const sdkRoot = sdkPath.stdout.trim()
  const frameworksRoot = join(sdkRoot, 'System/Library/Frameworks')
  const implementations = oneSwiftServiceInputs(
    join(sourcesRoot.apple, 'ios'),
    services.filter(
      (name) => oneService(name, sourcesRoot.platform).language === 'swift',
    ),
    {
      isMacOS: sdk === 'macosx',
      hasModule: (name) =>
        existsSync(join(frameworksRoot, name + '.framework')) ||
        existsSync(join(sdkRoot, 'usr/lib/swift', name + '.swiftmodule')) ||
        existsSync(join(sdkRoot, 'usr/include', name, 'module.modulemap')),
      updatesLauncher,
      ...(includeReactNative && {
        react: {
          root: join(repo, 'node_modules/react-native/React/Base'),
          linked: nativeInputs.sources,
        },
      }),
      platformImplementations,
    },
  )
  // iOS compiles the package API once, as module OneSwiftPackages that services import
  if (sdk !== 'macosx') {
    const packageFiles = swiftPackageSources.map((source) =>
      join(sourcesRoot.apple, 'ios', source),
    )
    const service = (file: string) => !packageFiles.includes(file)
    implementations.swiftSources = implementations.swiftSources.filter(service)
    for (const sources of implementations.serviceSources.values())
      sources.swift = sources.swift.filter(service)
  }
  const serviceHeader = join(output, 'OneServiceIncludes.h')
  const appleIosRoot = join(sourcesRoot.apple, 'ios')
  const frameworkImports = [...implementations.frameworks]
    .filter((name) =>
      existsSync(join(frameworksRoot, name + '.framework', 'Headers', name + '.h')),
    )
    .map((name) => `#import <${name}/${name}.h>`)
  const bridgeImports = [...implementations.bridgeHeaders].map((file) => {
    const rel = relative(appleIosRoot, file)
    return !leavesFolder(rel)
      ? `#import ${JSON.stringify(rel)}`
      : `#import ${JSON.stringify(file)}`
  })
  writeFileSync(
    serviceHeader,
    '#ifdef __OBJC__\n' +
      [...frameworkImports, ...bridgeImports].sort().join('\n') +
      '\n#endif\n',
  )
  const names = implementations.available
  if (names.length) {
    generateOneNitroBindings({
      dependencyRoot: repo,
      nitrogenPackage: createRequire(import.meta.url).resolve('nitrogen/package.json'),
      input,
      generated,
      platform: sourcesRoot.platform,
      apple: sourcesRoot.apple,
      moduleName: 'PeachOneControls',
      registrations: new Map(
        names.map((name) => [
          name,
          {
            language: 'swift',
            className: platformImplementations.get(name)?.className ?? 'Hybrid' + name,
          },
        ]),
      ),
    })
  } else {
    rmSync(generated, { recursive: true, force: true })
    rmSync(join(input, 'generated.inputs'), { force: true })
    for (const directory of ['ios/swift', 'ios/c++', 'shared/c++'])
      mkdirSync(join(generated, directory), { recursive: true })
    writeFileSync(
      join(generated, 'ios/PeachOneControls-Swift-Cxx-Bridge.hpp'),
      '#pragma once\n',
    )
    writeFileSync(
      join(generated, 'ios/PeachOneControls-Swift-Cxx-Umbrella.hpp'),
      '#pragma once\n#include "PeachOneControls-Swift.h"\n',
    )
  }
  const includes = join(output, 'nitro-include')
  const publicHeaders = [
    'AnyMap.hpp',
    'ArrayBuffer.hpp',
    'HybridObject.hpp',
    'Null.hpp',
    'Promise.hpp',
    'HybridNitroModulesProxy.hpp',
    'InstallNitro.hpp',
    'HybridObjectRegistry.hpp',
    'JSIConverter.hpp',
    'JSIHelpers.hpp',
    'NitroLogger.hpp',
    'Dispatcher.hpp',
    'JSCallback.hpp',
    'FastVectorCopy.hpp',
    'NitroHash.hpp',
    'NitroDefines.hpp',
    'PropNameIDCache.hpp',
    'ArrayBufferHolder.hpp',
    'PromiseHolder.hpp',
    'AnyMapUtils.hpp',
    'Result.hpp',
    'DateToChronoDate.hpp',
    'RuntimeError.hpp',
    'SwiftClosure.hpp',
  ]
  writeFileSync(
    join(includes, 'NitroModules/NitroModules.h'),
    '#include <Foundation/Foundation.h>\n#include <malloc/malloc.h>\n' +
      publicHeaders.map((name) => '#include "' + name + '"').join('\n') +
      '\n',
  )
  writeFileSync(
    join(includes, 'NitroModules/module.modulemap'),
    'module NitroModules { umbrella header "NitroModules.h" export * }\n',
  )
  const nitro = join(repo, 'node_modules/react-native-nitro-modules/ios')
  const nitroSwiftSources = ['core', 'utils'].flatMap((name) =>
    readdirSync(join(nitro, name))
      .filter((file) => file.endsWith('.swift'))
      .map((file) => join(nitro, name, file)),
  )
  nitroSwiftSources.push(
    join(nitro, 'views/HybridView.swift'),
    join(nitro, 'views/RecyclableView.swift'),
  )
  const swiftSources = readdirSync(join(generated, 'ios/swift'))
    .filter((file) => file.endsWith('.swift'))
    .map((file) => join(generated, 'ios/swift', file))
  if (names.length)
    swiftSources.push(join(generated, 'ios/PeachOneControlsAutolinking.swift'))
  swiftSources.push(...implementations.swiftSources)
  const nativeError = join(sourcesRoot.apple, 'ios/Nitro/OneNativeError.swift')
  if (!swiftSources.includes(nativeError)) swiftSources.push(nativeError)
  const sourceDirectories = [join(generated, 'shared/c++'), join(generated, 'ios/c++')]
  const sources = generatedCppSources(sourceDirectories)
  if (names.length)
    sources.push(
      join(generated, 'ios/PeachOneControls-Swift-Cxx-Bridge.cpp'),
      join(generated, 'ios/PeachOneControlsAutolinking.mm'),
    )
  const unavailableRegistry = join(output, 'OneUnavailableServices.cpp')
  writeFileSync(
    unavailableRegistry,
    '#include <NitroModules/HybridObjectRegistry.hpp>\n#include <stdexcept>\n' +
      '__attribute__((constructor)) static void registerUnavailableServices() {\n' +
      [...implementations.unavailable]
        .map(
          ([name, reason]) =>
            'margelo::nitro::HybridObjectRegistry::registerHybridObjectConstructor(' +
            JSON.stringify(name) +
            ', []() -> std::shared_ptr<margelo::nitro::HybridObject> { throw std::runtime_error(' +
            JSON.stringify(name + ': ' + reason) +
            '); });\n',
        )
        .join('') +
      '}\n',
  )
  sources.push(...implementations.sources)
  if (implementations.unavailable.size) sources.push(unavailableRegistry)
  const interop = interopFlags(
    [...nativeInputs.flags, '-I' + appleIosRoot],
    output,
    generated,
    sourceDirectories,
    sdk !== 'macosx',
  )
  const conditions = new Set(
    implementations.swiftSources.flatMap((file) =>
      [...readFileSync(file, 'utf8').matchAll(/\bONE_GROUP_\w+/g)].map(
        (match) => match[0],
      ),
    ),
  )
  return {
    nitroSwiftSources,
    swiftSources,
    sources,
    bridgeHeader: join(generated, 'ios/PeachOneControls-Swift-Cxx-Bridge.hpp'),
    umbrellaHeader: 'PeachOneControls-Swift-Cxx-Umbrella.hpp',
    serviceHeader,
    unavailable: Object.fromEntries(implementations.unavailable),
    serviceSources: implementations.serviceSources,
    ...interop,
    flags: [...interop.flags, '-include', serviceHeader],
    swiftFlags: [
      ...interop.swiftFlags,
      // the engine host serves arbitrary apps, so it keeps the always request.
      ...[...conditions, 'ONE_LOCATION_ALWAYS']
        .sort()
        .flatMap((condition) => ['-D', condition]),
    ],
  }
}

export function appleNitroModules(
  project: string,
  compiler: LoadedOneProjectOptions['nativeCompiler'],
  discovered: readonly string[],
) {
  const modules = new Map(
    (compiler?.iosNitroModules ?? []).map((entry) => {
      const options = typeof entry === 'string' ? { path: entry } : entry
      const root = realpathSync(resolve(project, options.path))
      // an explicit native source directory can be nested inside an npm package
      const checkGenerator = existsSync(join(root, 'package.json'))
      return [root, { ...options, checkGenerator }] as const
    }),
  )
  for (const path of discovered) {
    if (!modules.has(path)) modules.set(path, { path, checkGenerator: true })
  }
  return modules
}

export function appleNitroCppInputs(root: string) {
  const manifest = join(root, 'nitro.json')
  const config: unknown = JSON.parse(readFileSync(manifest, 'utf8'))
  const ios: unknown =
    typeof config === 'object' && config !== null && 'ios' in config ? config.ios : null
  const module =
    typeof ios === 'object' && ios !== null && 'iosModuleName' in ios
      ? ios.iosModuleName
      : null
  if (typeof module !== 'string' || !/^[A-Za-z_]\w*$/.test(module))
    throw new Error(`invalid iosModuleName in ${manifest}`)
  const generated = join(root, 'nitrogen/generated')
  const sourceDirectories = [join(generated, 'shared/c++'), join(generated, 'ios/c++')]
  const cpp = join(root, 'cpp')
  const cppFiles = existsSync(cpp)
    ? readdirSync(cpp, { recursive: true, encoding: 'utf8' }).map((file) =>
        join(cpp, file),
      )
    : []
  const sources = generatedCppSources(sourceDirectories.filter(existsSync))
  sources.push(
    ...cppFiles.filter((file) => /\.(?:cpp|mm)$/.test(file)),
    join(generated, 'ios', module + 'Autolinking.mm'),
  )
  return {
    module,
    generated,
    sources,
    includes: [...sourceDirectories, cpp],
    linkFlags: nativeSQLiteLinkFlags(
      cppFiles.filter((file) => /\.(?:cpp|hpp|h|mm)$/.test(file)),
    ),
  }
}

export function nitroPackageInputs(
  root: string,
  output: string,
  servicesDirectory: string,
  nativeFlags: string[],
  includeReactNative: boolean,
) {
  const { module, generated, sources, includes, linkFlags } = appleNitroCppInputs(root)
  sources.push(join(generated, 'ios', module + '-Swift-Cxx-Bridge.cpp'))
  const swiftSources = [join(root, 'ios'), join(generated, 'ios/swift')]
    .filter(existsSync)
    .flatMap((directory) =>
      readdirSync(directory, { recursive: true, encoding: 'utf8' })
        .filter((file) => file.endsWith('.swift'))
        .map((file) => join(directory, file)),
    )
  swiftSources.push(join(generated, 'ios', module + 'Autolinking.swift'))
  const views: string[] = []
  const viewHeaders: string[] = []
  const viewConfigs = join(generated, 'shared/json')
  for (const file of existsSync(viewConfigs) ? readdirSync(viewConfigs) : []) {
    if (!file.endsWith('Config.json')) continue
    const config: unknown = JSON.parse(
      readFileSync(join(generated, 'shared/json', file), 'utf8'),
    )
    if (
      typeof config !== 'object' ||
      !config ||
      !('uiViewClassName' in config) ||
      typeof config.uiViewClassName !== 'string'
    )
      throw new Error('invalid Nitro view config: ' + file)
    const name = config.uiViewClassName
    const base = 'Hybrid' + name + 'Spec'
    const swift = join(generated, 'ios/swift', base + '_cxx.swift')
    if (!existsSync(swift) || !readFileSync(swift, 'utf8').includes('func getView()'))
      throw new Error('Nitro view has no generated Apple view accessor: ' + name)
    const header = join(generated, 'ios/c++', base + 'Swift.hpp')
    const namespace = readFileSync(header, 'utf8').match(
      /^namespace\s+([\w:]+)\s*\{\s*$/m,
    )?.[1]
    if (!namespace) throw new Error('Nitro view namespace missing: ' + name)
    viewHeaders.push('#include ' + JSON.stringify(header))
    views.push(`peach::registerHybridView(${JSON.stringify(name)}, [](std::shared_ptr<margelo::nitro::HybridObject> object) {
  auto view = std::dynamic_pointer_cast<${namespace}::${base}Swift>(object);
  if (!view) throw std::invalid_argument("Nitro Hybrid View type mismatch");
  return peach::HybridView{view, [view] { return view->getSwiftPart().getView(); },
    [view] { view->getSwiftPart().beforeUpdate(); }, [view] { view->getSwiftPart().afterUpdate(); },
    [view] { view->getSwiftPart().onDropView(); }};
});`)
  }
  if (views.length) {
    const registry = join(output, module + 'HybridViews.mm')
    writeFileSync(
      registry,
      '#include ' +
        JSON.stringify(join(import.meta.dirname, 'PeachHybridView.h')) +
        '\n' +
        '#include <stdexcept>\n' +
        viewHeaders.join('\n') +
        '\n__attribute__((constructor)) static void registerViews() {\n' +
        views.join('\n') +
        '\n}\n',
    )
    sources.push(registry)
  }
  return {
    module,
    swiftSources,
    sources,
    bridgeHeader: join(generated, 'ios', module + '-Swift-Cxx-Bridge.hpp'),
    linkFlags,
    ...interopFlags(
      nativeFlags,
      servicesDirectory,
      generated,
      includes,
      includeReactNative,
    ),
  }
}

function interopFlags(
  nativeFlags: string[],
  output: string,
  generated: string,
  sourceDirectories: string[],
  includeEventEmitter = true,
) {
  const includes = join(output, 'nitro-include')
  // both sides of a regenerated service must agree on enum ordinals.
  const generatedFlags = sourceDirectories.map((directory) => '-I' + directory)
  return {
    flags: [
      ...generatedFlags,
      ...nativeFlags,
      ...(includeEventEmitter ? ['-include', 'React/RCTEventEmitter.h'] : []),
      '-I' + output,
      '-I' + join(generated, 'ios'),
    ],
    swiftFlags: [
      '-cxx-interoperability-mode=default',
      '-I',
      includes,
      '-I',
      output,
      ...[...generatedFlags, ...nativeFlags]
        .filter((flag) => flag.startsWith('-I'))
        .flatMap((flag) => ['-Xcc', flag]),
      '-Xcc',
      '-std=c++20',
    ],
  }
}
