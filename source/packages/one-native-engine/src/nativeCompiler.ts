import { existsSync, readdirSync } from 'node:fs'
import { createRequire } from 'node:module'
import { clientTreeShake } from '@one/bundler/client-tree-shake'
import {
  absorbedSafeAreaAliases,
  environmentAliases,
} from '@one/bundler/environment-aliases'
import { environmentGuard } from '@one/bundler/environment-guard'
import { frameworkFile } from '@one/bundler/framework-files'
import { dirname, join, modulePath, resolve } from '@one/bundler/host-paths'
import { importMetaEnvironment } from '@one/bundler/import-meta-environment'
import { loaderClient } from '@one/bundler/loader-client'
import { createModuleResolver } from '@one/bundler/module-resolver'
import { nativeSource } from '@one/bundler/native-source'
import { oneUI } from '@one/bundler/pipeline'
import {
  appEnvironment,
  nativePublicFiles,
  nativePublicWarning,
  type LoadedOneProjectOptions,
} from '@one/bundler/project-options'
import { rawResource } from '@one/bundler/raw-resource'
import { reactCompiler } from '@one/bundler/react-compiler'
import { oneStyleCompiler } from '@one/bundler/style-compiler'
import { typegpu } from '@one/bundler/typegpu'
import { createWebCss } from '@one/bundler/web-css'
import { publicEnvironment } from '@one/bundler/web-environment'
import { nativeAppInput } from '@one/native-engine/app-input'
import { compileNativeStylesheet } from '@one/runtime/core/web/pcss-compile'
import { resolveSdkFacade } from '../../one-v3/native/apple/sdk/facades'
import onePackage from '../../one-v3/package.json'
import { androidAppIconPreviews } from '../../one-v3/src/build/android/androidAppShell'
import {
  iosAppIconPreviews,
  iosLaunchScreenConfig,
} from '../../one-v3/src/build/ios/iosAppShell'
import { nativeAssetPlugin } from './assets'
import { desktopReactNativeFile } from './desktopReactNativeResolve'
import { hasFlowSyntax, nativeFlowSource, nativeFlowTransform } from './hostFlow'
import {
  animatedHeaderContext,
  animatedHeaderImport,
  expoVectorIcons,
  isReactNavigation7,
  resolveHostPackage,
  resolveMotionImport,
  resolveReactNativeManifest,
} from './hostPackages'
import { nativeAssetModule, nativeFontFile, nativePublicAssets } from './nativeAssets'
import { staticTemplateCompiler } from './staticTemplateCompiler'
import type { CompilerPlugin } from '@one/bundler'
import type { NativeEngineOptions } from '@one/native-engine'

const here = frameworkFile('packages/peach-engine/core-abi/ios')
const abi = frameworkFile('packages/peach-engine/core-abi')
const runtime = frameworkFile('packages/one-runtime/src')
const reactDOM = join(runtime, 'web/react-dom.ts')
const oneSource = frameworkFile('packages/one-v3/src')
const onePlatform = join(oneSource, 'platform')
const plainIOSFiles = new Map<string, string | undefined>()
// standalone ios imports of one modules prefer a matching standalone source
function plainIOSFile(path: string) {
  if (!plainIOSFiles.has(path)) {
    const plain = path.replace(/\.native$/, '') + '.plain'
    plainIOSFiles.set(
      path,
      [plain + '.ios.ts', plain + '.ios.tsx', plain + '.ts', plain + '.tsx'].find(
        (file) => existsSync(file),
      ),
    )
  }
  return plainIOSFiles.get(path)
}
const desktopControls = {
  AppCommands: 'AppCommands.macos.ts',
  Button: 'Button.macos.tsx',
  Image: 'Image.macos.tsx',
  PopUpButton: 'PopUpButton.macos.tsx',
  SegmentedControl: 'SegmentedControl.macos.tsx',
  Toggle: 'Toggle.macos.tsx',
}
const desktopControlsId = '@one/internal/desktop-controls'
const fontVariations = 'react-native/Libraries/StyleSheet/processFontVariationSettings'

const oneAppleControls = new Map(
  Object.entries(onePackage.exports).filter(([name]) => name.startsWith('./ios/')),
)
const nativeImports = new Map([
  ['TurboModuleRegistry', join(abi, 'react-native/turbo-module-registry.ts')],
  ['RendererProxy', join(runtime, 'react-native/native-renderer.ts')],
  [
    'createReactNativeComponentClass',
    join(abi, 'react-native/native-component-class.ts'),
  ],
  ['UIManager', join(abi, 'react-native/native-ui-manager.ts')],
  ['NativeComponentRegistry', join(abi, 'react-native/native-component-registry.ts')],
  ['requireNativeComponent', join(abi, 'react-native/native-component-registry.ts')],
  ['codegenNativeCommands', join(runtime, 'native/commands.ts')],
])

export function coreNativeCompiler({
  root,
  platform,
  mode,
  routerRoot,
  oneOptions,
  dependencyRoot = root,
  nativeAssets,
  linkedSwiftRoutes = true,
}: {
  root: string
  platform: 'ios' | 'macos' | 'android' | 'linux' | 'windows'
  mode: 'development' | 'production'
  routerRoot?: string
  oneOptions?: LoadedOneProjectOptions
  dependencyRoot?: string
  nativeAssets?: Map<string, Uint8Array>
  linkedSwiftRoutes?: boolean
}): Pick<
  NativeEngineOptions,
  'define' | 'alias' | 'conditions' | 'projectPackages' | 'plugins' | 'bunPlugins'
> {
  const projectRequire = createRequire(join(root, 'package.json'))
  const dependencyRequire =
    dependencyRoot === root
      ? projectRequire
      : createRequire(join(dependencyRoot, 'package.json'))
  const reactNativeManifest =
    resolveReactNativeManifest(projectRequire) ??
    (dependencyRequire === projectRequire
      ? null
      : resolveReactNativeManifest(dependencyRequire))
  const rn = reactNativeManifest && dirname(reactNativeManifest)
  const nativeOptions = oneOptions?.native || undefined
  const plain = nativeOptions?.reactNative === false
  const fromReactNative =
    !plain && reactNativeManifest ? createRequire(reactNativeManifest) : undefined
  const installed = fromReactNative?.('react-native/package.json')
  const hasAssetRegistry = Boolean(installed?.exports?.['./asset-registry'])
  const assetRegistry = hasAssetRegistry
    ? 'react-native/asset-registry'
    : '@react-native/assets-registry/registry'
  const desktopOne =
    !plain && (platform === 'macos' || platform === 'linux')
      ? modulePath(dirname(projectRequire.resolve('one/package.json')))
      : null
  const desktop: CompilerPlugin | null =
    platform === 'macos'
      ? {
          name: 'core-macos-controls',
          resolve(specifier) {
            if (desktopOne && specifier === desktopControlsId)
              return { kind: 'virtual', id: desktopControlsId }
            if (specifier === 'one/macos/layout')
              return {
                kind: 'file',
                path: nativeAppInput(join(abi, 'macos/layout.tsx')),
              }
          },
          load: {
            filter: /^@one\/internal\/desktop-controls$/,
            run(_id, _environment, kind) {
              if (kind !== 'virtual' || !desktopOne) return
              const imports = Object.entries(desktopControls).map(([name, file]) => {
                const path = join(desktopOne, 'src/platform/mac', file)
                return `import { ${name} } from ${JSON.stringify(path)}`
              })
              return {
                loader: 'js',
                contents: `${imports.join('\n')}
export const macOS = Object.freeze({ ${Object.keys(desktopControls).join(', ')} })`,
              }
            },
          },
        }
      : null
  const absorbed = routerRoot === undefined ? absorbedSafeAreaAliases(root, 'native') : {}
  let transformFlow: ReturnType<typeof nativeFlowTransform> | undefined
  const alias = oneOptions?.alias
  const oneApp = alias?.[platform]?.one
  const isFrameworkApp =
    oneApp &&
    [
      'app.platform.ios.ts',
      'app.android.ts',
      'app.ui.android.ts',
      'app.macos.native.ts',
      'app.ui.macos.ts',
      'app.linux.native.ts',
      'app.ui.linux.ts',
      'app.ui.windows.ts',
    ].some((entry) => join(oneSource, 'app', entry) === oneApp)
  const plainAndroid = plain && platform === 'android'
  const nativeAppCSS = nativeOptions?.css
  const controlCSS = isFrameworkApp
  const manifest = nativeOptions?.app
  const iconPreviews =
    platform === 'android'
      ? androidAppIconPreviews(manifest)
      : platform === 'ios'
        ? iosAppIconPreviews(manifest)
        : undefined
  const publicFiles =
    oneOptions && nativeAssets && mode === 'production'
      ? nativePublicFiles(root, nativeOptions?.public ?? true)
      : []
  const publicWarning = nativePublicWarning(publicFiles)
  if (publicWarning) console.warn(`warning ${publicWarning}`)
  const publicAssets = nativeAssets && nativePublicAssets(publicFiles, nativeAssets)
  const publicValues = publicEnvironment(root, mode, oneOptions?.skipEnv ? {} : undefined)
  const environment = {
    ...publicValues,
    VITE_ENVIRONMENT: platform,
    VITE_NATIVE: '1',
    ONE_PLATFORM: platform,
    ONE_REACT_RUNTIME: process.env.ONE_REACT_RUNTIME ?? 'one',
    ...(oneOptions?.style && {
      ONE_STYLE_MEDIA: JSON.stringify(oneOptions.style.media),
    }),
    ...appEnvironment(oneOptions?.app),
    EXPO_OS: platform,
  }
  const frameworkManifest = resolve(oneSource, '../package.json')
  const resolveFramework = createModuleResolver()({
    conditionNames: [
      platform,
      ...(plain ? ['one-native'] : ['react-native']),
      'import',
      'default',
    ],
  })
  const plugin = {
    name: 'core-native-host',
    resolve(specifier, importer) {
      // the host and generated images must use the same dependencies as the app's React Native.
      if (fromReactNative) {
        const dependency =
          importer.startsWith(abi + '/') &&
          specifier.match(/^(@react-native\/[^/]+|abort-controller)(?:\/|$)/)?.[1]
        if (
          specifier === assetRegistry ||
          (dependency && installed.dependencies?.[dependency])
        )
          return { kind: 'file', path: modulePath(fromReactNative.resolve(specifier)) }
        // react native 0.81 has no font variations, so its text ignores them.
        if (
          specifier === fontVariations &&
          rn &&
          !existsSync(join(rn, 'Libraries/StyleSheet/processFontVariationSettings.js'))
        )
          return { kind: 'virtual', id: fontVariations }
      }
      if (specifier === 'react-dom')
        return {
          kind: 'file',
          path:
            importer === reactDOM
              ? modulePath(
                  projectRequire.resolve(specifier, { paths: [root, dependencyRoot] }),
                )
              : reactDOM,
        }
      if (specifier === 'one/jsx-runtime' || specifier === 'one/jsx-dev-runtime')
        return {
          kind: 'file',
          path: join(oneSource, specifier.slice('one/'.length) + '.ts'),
        }
      if (
        platform === 'ios' &&
        specifier === 'scheduler' &&
        importer.includes('/react-reconciler/cjs/')
      ) {
        return {
          kind: 'file',
          path: modulePath(createRequire(importer).resolve('scheduler/index.native.js')),
        }
      }
      if (
        !plain &&
        (specifier === '@one/runtime/native/view' ||
          (specifier.endsWith('/native/view') &&
            resolve(dirname(importer), specifier) === join(runtime, 'native/view')))
      )
        return { kind: 'file', path: join(runtime, 'react-native/native-view.tsx') }
      if (
        plain &&
        specifier.endsWith('/hostView.native') &&
        resolve(dirname(importer), specifier) === join(onePlatform, 'hostView.native')
      )
        return { kind: 'file', path: join(onePlatform, 'hostView.plain.ts') }
      if (
        plain &&
        specifier === './syncInstaller' &&
        importer === join(onePlatform, 'syncNative.ts')
      )
        return {
          kind: 'file',
          path: join(onePlatform, 'syncInstaller.plain.ts'),
        }
      // both Android hosts serve One's services from the activity, as @one/* calls
      if (platform === 'android') {
        if (specifier.startsWith('.') && importer.startsWith(onePlatform + '/')) {
          const path =
            resolve(dirname(importer), specifier).replace(/\.native$/, '') +
            '.plain.android.ts'
          if (existsSync(path)) return { kind: 'file', path }
        }
        if (
          specifier === './driver' &&
          importer === join(onePlatform, 'native-source/index.native.ts')
        ) {
          return {
            kind: 'file',
            path: join(runtime, 'android/native-source-driver.ts'),
          }
        }
      }
      if (plainAndroid) {
        if (
          specifier === 'react-native' &&
          dirname(importer) === join(onePlatform, 'specs') &&
          /\/OneNative(?:Blur|Camera|EdgeFade|Mask|Pager)NativeComponent\.native\.ts$/.test(
            importer,
          )
        )
          return { kind: 'file', path: join(abi, 'android/ui-codegen.ts') }
      }
      if (specifier === 'one/markdown') {
        const markdown = onePackage.exports['./markdown']
        return {
          kind: 'file',
          path: resolve(oneSource, '..', markdown[platform]),
        }
      }
      if (platform === 'android' && specifier === 'one/android/back')
        return { kind: 'file', path: join(onePlatform, 'back.android.ts') }
      if (platform === 'android' && specifier === 'one/android-runtime')
        return { kind: 'file', path: join(onePlatform, 'sdk/androidRuntime.ts') }
      const androidPackage = /^one\/android\/(\w+(?:\.\w+)+)$/.exec(specifier)?.[1]
      if (platform === 'android' && androidPackage)
        return {
          kind: 'file',
          path: resolve(
            oneSource,
            '../native/android/sdk/modules',
            androidPackage + '.mjs',
          ),
        }
      if (platform === 'linux' && specifier === 'one/linux-runtime')
        return { kind: 'file', path: join(onePlatform, 'sdk/linuxRuntime.ts') }
      const linuxNamespace = /^one\/linux\/(\w+)$/.exec(specifier)?.[1]
      if (platform === 'linux' && linuxNamespace)
        return {
          kind: 'file',
          path: resolve(
            oneSource,
            '../native/linux/gir/modules',
            linuxNamespace + '.mjs',
          ),
        }
      if (specifier === 'one/style' && (platform === 'ios' || plain))
        return {
          kind: 'file',
          path: resolve(onePlatform, '../style/index.ts'),
        }
      if (specifier === 'one/crypto' && (platform === 'ios' || platform === 'macos'))
        return {
          kind: 'file',
          path: join(
            onePlatform,
            'crypto',
            plain ? 'index.plain.ios.ts' : 'index.native.ts',
          ),
        }
      if (platform === 'macos' || plain) {
        if (
          specifier === '../serviceDriver.native' &&
          resolve(dirname(importer), specifier) ===
            join(onePlatform, 'serviceDriver.native')
        )
          return {
            kind: 'file',
            path: join(onePlatform, 'serviceDriver.plain.ios.ts'),
          }
        if (
          plain &&
          specifier === './driver' &&
          importer === join(onePlatform, 'native-source/index.native.ts')
        )
          return {
            kind: 'file',
            path: join(onePlatform, 'native-source/driver.ios.ts'),
          }
      }
      if (platform === 'linux' && specifier === 'one/keyboard')
        return {
          kind: 'file',
          path: resolve(
            oneSource,
            'keyboard',
            plain ? 'index.web.ts' : 'index.linux.native.ts',
          ),
        }
      if (
        isFrameworkApp &&
        (platform === 'linux' || platform === 'macos' || platform === 'windows') &&
        (specifier === 'one/game' ||
          (platform !== 'windows' && specifier === 'one/desktop'))
      )
        return {
          kind: 'file',
          path: resolve(
            oneSource,
            '..',
            specifier === 'one/game'
              ? onePackage.exports['./game']
              : onePackage.exports['./desktop'].default,
          ),
        }
      if (
        platform === 'android' &&
        !plainAndroid &&
        specifier === './composeImageSource.android' &&
        importer === join(onePlatform, 'compose.android.tsx')
      )
        return {
          kind: 'file',
          path: join(abi, 'android/compose-image-source.ts'),
        }
      if (Object.hasOwn(absorbed, specifier))
        return { kind: 'file', path: absorbed[specifier] }
      if (platform === 'ios') {
        if (plain) {
          const filePath =
            specifier.startsWith('.') && importer.startsWith(oneSource + '/')
              ? resolve(dirname(importer), specifier)
              : specifier
          if (filePath.startsWith(oneSource + '/')) {
            // specialization emits absolute filenames; relative filenames with extensions stay literal.
            const file = plainIOSFile(
              specifier === filePath ? filePath.replace(/\.tsx?$/, '') : filePath,
            )
            if (file) return { kind: 'file', path: file }
          }
          if (
            specifier === 'react-native' &&
            importer.startsWith(onePlatform + '/specs/') &&
            /\/OneNative\w+NativeComponent\.native\.ts$/.test(importer)
          ) {
            return { kind: 'file', path: join(here, 'swift-ui-codegen.tsx') }
          }
        }
        const control = oneAppleControls.get('.' + specifier.slice('one'.length))
        if (specifier.startsWith('one/ios/') && typeof control === 'string')
          return {
            kind: 'file',
            path: resolve(oneSource, '..', control),
          }
        if (specifier === 'one/ios-runtime') {
          return {
            kind: 'file',
            path: resolve(
              onePlatform,
              'sdk',
              plain ? 'iosRuntime.ui.ios.ts' : 'iosRuntime.native.ts',
            ),
          }
        }
        const facade = resolveSdkFacade(specifier)
        if (facade) return { kind: 'file', path: facade }
      }
      // nitro's optional worklets import must resolve as an app dependency
      if (plain && specifier === 'react-native-worklets') return
      const hostPackage = resolveHostPackage(specifier, importer, plain)
      if (hostPackage) return { kind: 'file', path: hostPackage }
      const motion = resolveMotionImport(specifier, importer)
      if (motion) return { kind: 'file', path: motion }
      if (
        /(^|\/)Animated\/Animated(?:\.js)?$/.test(specifier) &&
        (specifier.startsWith('react-native/') || importer.includes('/react-native/'))
      )
        return { kind: 'file', path: join(abi, 'react-native/animated.tsx') }
      if (
        specifier === '../../common' &&
        importer.endsWith('/react-native-reanimated/src/animation/spring/springUtils.ts')
      )
        return {
          kind: 'file',
          path: resolve(dirname(importer), specifier, 'logger.ts'),
        }
      if (
        /(^|\/)VirtualizedList(?:\.js)?$/.test(specifier) &&
        resolve(dirname(importer), specifier)
          .replace(/\.js$/, '')
          .endsWith('/@react-native/virtualized-lists/Lists/VirtualizedList')
      )
        return {
          kind: 'file',
          path: join(here, 'native-virtualized-list.tsx'),
        }
      if (animatedHeaderImport.test(specifier))
        return { kind: 'file', path: animatedHeaderContext(projectRequire) }
      const expoIcons = expoVectorIcons(specifier, projectRequire)
      if (expoIcons) return { kind: 'file', path: expoIcons }
      if (
        specifier === './native-stack-version' &&
        importer === join(here, 'native-stack.tsx') &&
        isReactNavigation7(projectRequire)
      )
        return { kind: 'file', path: join(here, 'native-stack-version-7.ts') }
      if (
        (platform === 'ios' || platform === 'android') &&
        importer.includes('/@react-navigation/elements/') &&
        /^\.\/(?:Header\/)?Header(?:Height|Shown)Context(?:\.[jt]sx?)?$/.test(specifier)
      ) {
        return {
          kind: 'file',
          path: join(runtime, 'ios/stack-header-contexts.ts'),
        }
      }
      if (
        /^react-native-reanimated\/src\/component\/SharedTransitionBoundary(?:\.tsx?)?$/.test(
          specifier,
        )
      )
        return {
          kind: 'file',
          path: join(runtime, 'react-native/reanimated-shared-transition.ts'),
        }
      if (
        /NativeRNCWebViewModule(?:\.ts)?$/.test(specifier) &&
        importer.includes('/react-native-webview/')
      )
        return { kind: 'file', path: join(here, 'native-webview-module.ts') }
      // Expo loads RN's environment explicitly. The compatibility entry already
      // owns setup, including the host's fetch and scheduler.
      if (
        !plain &&
        (specifier === 'react-native/setup-env' ||
          specifier === 'react-native/Libraries/Core/InitializeCore')
      )
        return { kind: 'file', path: join(abi, 'react-native/native.ts') }
      if (specifier === 'react-native')
        return {
          kind: 'file',
          path: plain
            ? frameworkFile(
                'packages/peach-engine/core-abi/react-native/native-modules.ts',
              )
            : join(
                abi,
                platform === 'android'
                  ? 'android/react-native.ts'
                  : 'react-native/native.ts',
              ),
        }
      const target = nativeImports.get(
        (specifier.split('/').at(-1) ?? '').replace(/\.js$/, ''),
      )
      if (
        target &&
        (importer.includes('/react-native/') || specifier.startsWith('react-native/'))
      )
        return { kind: 'file', path: target }
      if (platform === 'macos' || platform === 'linux') {
        const keyboard = 'Libraries/Components/Keyboard/Keyboard'
        const source = specifier.replace(/\.js$/, '')
        if (
          source === 'react-native/' + keyboard ||
          (source.startsWith('.') &&
            importer.includes('/react-native/') &&
            resolve(dirname(importer), source).endsWith('/react-native/' + keyboard))
        )
          return {
            kind: 'file',
            path: join(abi, 'native/desktop-keyboard.ts'),
          }
        const file = desktopReactNativeFile(importer, specifier, desktopOne, platform)
        if (file) return { kind: 'file', path: file }
      }
      if (
        (platform === 'ios' || platform === 'android') &&
        /\/NativeStackView(?:\.native)?(?:\.js)?$/.test(specifier) &&
        importer.includes('/@react-navigation/native-stack/')
      )
        return {
          kind: 'file',
          path:
            platform === 'android'
              ? join(abi, 'react-native/android-native-stack.tsx')
              : join(here, 'native-stack.tsx'),
        }
      if (isFrameworkApp && specifier.startsWith('one/')) {
        // resolve the runtime export beside the compiler, outside the app's editor type paths.
        const { path } = resolveFramework(
          frameworkManifest,
          onePackage.name + specifier.slice(3),
        )
        if (path) return { kind: 'file', path }
      }
      if (
        importer.startsWith(join(oneSource, 'game') + '/') &&
        /^typegpu(?:\/|$)/.test(specifier)
      ) {
        const path =
          resolveFramework(join(root, 'package.json'), specifier).path ??
          (dependencyRoot !== root
            ? resolveFramework(join(dependencyRoot, 'package.json'), specifier).path
            : undefined)
        if (path) return { kind: 'file', path }
        throw new Error(
          'one/game requires the optional peer dependency "typegpu". Install it with: bun add typegpu',
        )
      }
      return undefined
    },
    load: {
      filter: /\/processFontVariationSettings$/,
      run(_id, _environment, kind) {
        if (kind === 'virtual')
          return { loader: 'js', contents: 'export default () => undefined' }
      },
    },
  } satisfies CompilerPlugin
  const flowStrip: CompilerPlugin = {
    name: 'core-native-flow',
    transform: {
      filter: nativeFlowSource,
      run(module, id) {
        if (typeof module.contents !== 'string')
          throw new Error(`expected text source: ${id}`)
        if (!hasFlowSyntax(module.contents, id)) return module
        transformFlow ??= nativeFlowTransform(
          projectRequire,
          dependencyRequire === projectRequire ? undefined : dependencyRequire,
        )
        return { ...module, ...transformFlow(module.contents, id) }
      },
    },
  }
  const styles =
    plain || platform === 'ios' || platform === 'macos'
      ? oneStyleCompiler(platform, oneOptions?.style?.media, undefined, {
          registry: nativeAppInput(join(runtime, 'one/native-stylesheets.tsx')),
          compile: compileNativeStylesheet,
        })
      : undefined
  const staticTemplates =
    (platform === 'ios' && plain) ||
    (platform === 'macos' && nativeOptions?.reactNative !== true)
  // the app's export conditions apply to native builds as they do to the web build
  const conditions = [
    ...(plain ? ['one-native'] : []),
    ...(oneOptions?.bun?.conditions ?? []),
  ]
  return {
    bunPlugins: oneOptions?.bun?.plugins,
    conditions: conditions.length ? conditions : undefined,
    define: {
      ...(fromReactNative && {
        __ONE_RN_ASSET_REGISTRY__: String(hasAssetRegistry),
        __ONE_RN_EXTERNAL_ABORT__: String(
          Boolean(installed.dependencies?.['abort-controller']),
        ),
      }),
      ...Object.fromEntries(
        Object.entries(environment).map(([key, value]) => [
          `process.env.${key}`,
          JSON.stringify(value),
        ]),
      ),
      'process.env.ONE_SERVER_URL':
        JSON.stringify(process.env.ONE_SERVER_URL ?? oneOptions?.app?.url) ?? 'undefined',
      'process.env.VXRN_PLATFORM': JSON.stringify(platform),
      ...(publicFiles.length && {
        'process.env.ONE_PUBLIC_ASSETS': JSON.stringify(JSON.stringify(publicAssets)),
      }),
      ...(iconPreviews && {
        'process.env.ONE_APP_ICONS': JSON.stringify(JSON.stringify(iconPreviews)),
      }),
      ...(nativeOptions?.app?.splash && {
        'process.env.ONE_LAUNCH_SCREEN': JSON.stringify(
          JSON.stringify(iosLaunchScreenConfig(nativeOptions.app.splash)),
        ),
      }),
      ...oneOptions?.nativeCompiler?.define,
    },
    alias: {
      react: modulePath(
        dirname(projectRequire.resolve('react', { paths: [root, dependencyRoot] })),
      ),
      ...(rn && {
        'react-native/Libraries': join(rn, 'Libraries'),
        'react-native/src': join(rn, 'src'),
      }),
    },
    projectPackages: [
      'one',
      'react-native',
      '@react-navigation/core',
      '@react-navigation/native',
      '@react-navigation/elements',
      'typegpu',
    ],
    plugins: [
      flowStrip,
      ...(oneOptions?.nativeCompiler?.plugins ?? []),
      importMetaEnvironment(environment),
      environmentGuard(oneOptions?.environmentGuards),
      ...(desktop ? [desktop] : []),
      rawResource(root),
      ...(isFrameworkApp
        ? [oneUI({ kind: 'file', path: oneApp }, true, alias?.[platform])]
        : []),
      ...(alias?.native || alias?.[platform] ? [environmentAliases(root, alias)] : []),
      {
        ...plugin,
        resolve(specifier, importer) {
          const result = plugin.resolve(specifier, importer)
          return result?.kind === 'file'
            ? { ...result, path: nativeAppInput(result.path) }
            : result
        },
      },
      nativeAssetPlugin((file, urlOnly) =>
        nativeAssetModule(
          file,
          root,
          platform,
          !urlOnly && !plain && (!isFrameworkApp || file.includes('/node_modules/'))
            ? assetRegistry
            : undefined,
          nativeAssets,
        ),
      ),
      ...(oneOptions?.typegpu ? [typegpu(root)] : []),
      ...(styles ? [styles.plugin] : []),
      ...(staticTemplates ? [staticTemplateCompiler(styles?.literalClasses)] : []),
      ...(oneOptions && oneOptions.native !== false && (nativeAppCSS || controlCSS)
        ? [
            createWebCss(root, undefined, {
              registry: nativeAppInput(join(runtime, 'one/native-stylesheets.tsx')),
              assetLinker: nativeAppInput(join(abi, 'web/stylesheet-assets.ts')),
              compile: compileNativeStylesheet,
              fontFile:
                platform === 'android' && nativeAssets
                  ? (file) => nativeFontFile(file, nativeAssets)
                  : undefined,
              include: nativeAppCSS
                ? undefined
                : (file) => file.startsWith(oneSource + '/'),
            }).plugin,
          ]
        : []),
      nativeSource(
        root,
        nativeAppInput(join(abi, 'android/kotlin-source-view.tsx')),
        plainAndroid,
        linkedSwiftRoutes,
      ),
      ...(routerRoot === undefined
        ? []
        : [loaderClient(root, routerRoot, alias), clientTreeShake(root, routerRoot)]),
      {
        name: 'core-native-worklets',
        transform: {
          filter: /\.[cm]?[jt]sx?$/,
          run(module, path) {
            if (plain || typeof module.contents !== 'string') return
            const source = module.contents
            const kernels =
              !path.includes('/node_modules/') &&
              /useAnimatedStyle|useDerivedValue|useAnimatedReaction/.test(source)
            if (!kernels && !/['"]worklet['"]/.test(source)) return
            return import('../../../scripts/lib/reanimated-bundle-plugin').then(
              ({ transformNativeWorklet }) => ({
                ...module,
                ...transformNativeWorklet(source, path, module.map, kernels),
              }),
            )
          },
        },
      },
      reactCompiler(root, oneOptions ?? {}, platform),
    ],
  }
}
