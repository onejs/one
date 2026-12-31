import {
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  realpathSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { absorbedSafeAreaAliases } from '@one/bundler/environment-aliases'
import { frameworkFile } from '@one/bundler/framework-files'
import { dirname, join, modulePath, resolve } from '@one/bundler/host-paths'
import { nativeSourceContract } from '@one/bundler/native-source-contract'
import { loadOneOptions, loadProjectRoutes } from '@one/bundler/project-options'
import {
  frameworkGeneratedHeader,
  linkedSwiftRouteBindings,
  swiftPackageDirOf,
  swiftPackageDirectories,
  swiftPackageId,
} from '@one/bundler/swift-package-id'
import { androidKotlinRouteSource } from './android/androidKotlinRoutes'
import {
  frameworkRoutes,
  swiftRootLayout,
  swiftRouteBindings,
  writeFrameworkGeneratedFile,
} from './generate'
import { nativeSubpaths, nativeVariant } from './subpaths'
import type { IOSModuleUpdateBindings } from '../updates/iosModuleUpdates'

const FILE_INPUT_PATTERN = /type\s*=\s*["']file["']|\bshowPicker\b/
// `type: 'file'` alone is any object. it is a file input once an input takes its props from one
const FILE_PROPS_PATTERN = /type\s*:\s*["']file["']/
const INPUT_PROPS_PATTERN = /<input\b[\s\S]*\{\s*\.\.\.|["']input["']/
const CLIPBOARD_ITEM_PATTERN = /\bClipboardItem\b/
const NAVIGATOR_PATTERN = /\bnavigator\b/
const CLIPBOARD_PROP_PATTERN = /\bclipboard\b/
const SKIP_SCAN_DIRS = new Set([
  'node_modules',
  '.git',
  'dist',
  'build',
  'ios',
  'android',
  'out',
  '.one',
  '.next',
])

function scanProjectWebFeatures(root: string): {
  fileInput: boolean
  clipboard: boolean
} {
  let fileInput = false
  let fileProps = false
  let inputProps = false
  let clipboard = false
  const stack = [root]
  while (stack.length && !(fileInput && clipboard)) {
    const directory = stack.pop()!
    for (const entry of readdirSync(directory, { withFileTypes: true })) {
      if (entry.isDirectory()) {
        if (!SKIP_SCAN_DIRS.has(entry.name) && !entry.name.startsWith('.'))
          stack.push(join(directory, entry.name))
        continue
      }
      if (!entry.isFile() || !/\.(?:[cm]?[jt]sx?)$/.test(entry.name)) continue
      const contents = readFileSync(join(directory, entry.name), 'utf8')
      if (!fileInput) {
        fileProps ||= FILE_PROPS_PATTERN.test(contents)
        inputProps ||= INPUT_PROPS_PATTERN.test(contents)
        fileInput = FILE_INPUT_PATTERN.test(contents) || (fileProps && inputProps)
      }
      if (
        !clipboard &&
        (CLIPBOARD_ITEM_PATTERN.test(contents) ||
          (NAVIGATOR_PATTERN.test(contents) && CLIPBOARD_PROP_PATTERN.test(contents)))
      )
        clipboard = true
      if (fileInput && clipboard) break
    }
  }
  return { fileInput, clipboard }
}

export async function generateIOSApp(
  projectRoot: string,
  output: string,
  {
    defer = false,
    development = defer,
    moduleSource = false,
    wasm = false,
  }: {
    defer?: boolean
    development?: boolean
    moduleSource?: boolean
    wasm?: boolean
  } = {},
) {
  return generateNativeApp(projectRoot, output, {
    defer,
    development,
    platform: 'ios',
    moduleSource,
    wasm,
  })
}

export async function generateMacOSApp(
  projectRoot: string,
  output: string,
  routerRoot?: string,
  reactNative?: boolean,
) {
  return generateNativeApp(projectRoot, output, {
    platform: 'macos',
    routerRoot,
    reactNative,
  })
}

export async function generateAndroidApp(
  projectRoot: string,
  output: string,
  options: { defer?: boolean; development?: boolean } = {},
) {
  return generateNativeApp(projectRoot, output, { ...options, platform: 'android' })
}

export async function generateNativeApp(
  projectRoot: string,
  output: string,
  {
    defer = false,
    development = defer,
    platform,
    reactNative,
    moduleSource = false,
    wasm = false,
    routerRoot: requestedRoot,
  }: {
    defer?: boolean
    development?: boolean
    platform: 'ios' | 'macos' | 'android' | 'linux' | 'windows'
    reactNative?: boolean
    moduleSource?: boolean
    wasm?: boolean
    routerRoot?: string
  },
) {
  const options = await loadOneOptions(projectRoot)
  const { router, setupFile } = options
  const native =
    options.native === false || reactNative === undefined
      ? options.native
      : { ...options.native, reactNative }
  const nativeOptions = native === false ? undefined : native
  const rootWrapper = nativeOptions?.rootWrapper
  const plain = nativeOptions?.reactNative === false
  const manifest = nativeOptions?.app
  const scheme = manifest?.scheme
  const projectRoutes = await loadProjectRoutes(projectRoot, options, requestedRoot)
  const { routerRoot, directory: routerDirectory } = projectRoutes
  const {
    manifest: routeManifest,
    commands,
    desktop,
  } = projectRoutes.scan({
    platform,
    native: true,
    ignored: router?.ignoredRouteFiles,
    defaultMode: options.web?.defaultRenderMode,
  })
  const commandFile = commands && resolve(routerDirectory, commands)
  const desktopFile =
    (platform === 'macos' || platform === 'linux') &&
    desktop &&
    resolve(routerDirectory, desktop)
  const layouts = new Set(routeManifest.layouts.map(({ file }) => file))
  const routes = [
    ...new Set([...layouts, ...routeManifest.pages.map(({ file }) => file)]),
  ]
  const apple = !wasm && (platform === 'ios' || platform === 'macos')
  const bindings =
    (apple || wasm) && routes.some((file) => file.endsWith('.swift'))
      ? frameworkRoutes(routerDirectory, routeManifest)
      : []
  const swiftRoot = swiftRootLayout(bindings)
  const nativeRoot = apple ? swiftRoot : undefined
  const rootPackage = nativeRoot && swiftPackageDirOf(nativeRoot.file)
  const swiftFiles = new Map<string, string>()
  if (apple) {
    const swiftPackages = new Set([
      projectRoot,
      ...swiftPackageDirectories(projectRoot, platform).values(),
    ])
    const swiftRoutes = bindings.filter((route) => route.language === 'swift')
    const iosPackage =
      platform === 'ios' && swiftRoutes.length
        ? swiftPackageDirOf((nativeRoot ?? swiftRoutes[0]).file)
        : undefined
    for (const route of swiftRoutes) {
      const directory = iosPackage ?? swiftPackageDirOf(route.file)
      if (!directory) throw new Error(`${route.file} needs a Package.swift`)
      if (platform === 'macos' && nativeRoot && directory !== rootPackage)
        throw new Error(
          `${route.file}: macOS Swift-root routes must be in the root layout's Swift package`,
        )
      swiftPackages.add(directory)
      swiftFiles.set(route.file, linkedSwiftRouteBindings(directory, platform))
    }
    const wanted = new Set(swiftFiles.values())
    for (const directory of swiftPackages) {
      const stale = linkedSwiftRouteBindings(directory, platform)
      if (
        !wanted.has(stale) &&
        existsSync(stale) &&
        readFileSync(stale, 'utf8').startsWith(frameworkGeneratedHeader)
      )
        rmSync(stale, { force: true })
    }
    for (const file of wanted)
      writeFrameworkGeneratedFile(
        file,
        swiftRouteBindings(
          bindings.filter(
            (route) => route.language !== 'swift' || swiftFiles.get(route.file) === file,
          ),
          nativeRoot,
          true,
        ),
      )
  }
  const warmStart = platform === 'ios' && router?.restore
  const schemes = [...new Set([scheme ?? [], router?.linking?.scheme ?? []].flat())]
  const linking = schemes.length
    ? { ...router?.linking, scheme: schemes }
    : router?.linking
  const preload =
    platform === 'ios'
      ? undefined
      : [...new Set(routeManifest.layouts.map(({ file }) => file))]
  const setup =
    typeof setupFile === 'string'
      ? setupFile
      : platform === 'ios'
        ? setupFile && ('native' in setupFile ? setupFile.native : setupFile.ios)
        : platform === 'android'
          ? (setupFile?.android ?? setupFile?.native)
          : setupFile?.[platform]
  const runtime =
    platform === 'windows'
      ? frameworkFile('packages/one-v3/src/router/windowsEntry.tsx')
      : platform === 'android'
        ? plain
          ? frameworkFile('packages/one-v3/src/router/androidUIEntry.tsx')
          : frameworkFile('packages/one-v3/src/router/nativeEntry.android.tsx')
        : platform === 'linux'
          ? plain
            ? frameworkFile('packages/one-v3/src/router/linuxUIEntry.tsx')
            : frameworkFile('packages/one-v3/src/router/nativeEntry.linux.tsx')
          : plain
            ? platform === 'macos'
              ? frameworkFile('packages/one-v3/src/router/macUIEntry.native.tsx')
              : frameworkFile('packages/one-v3/src/router/appleUIEntry.native.tsx')
            : frameworkFile('packages/one-v3/src/router/nativeEntry.native.tsx')
  const entry = join(output, 'one-entry.tsx')
  const appModule =
    platform === 'ios'
      ? frameworkFile('packages/one-v3/src/app/app.platform.ios.ts')
      : platform === 'windows'
        ? frameworkFile('packages/one-v3/src/app/app.ui.windows.ts')
        : platform === 'macos'
          ? plain
            ? frameworkFile('packages/one-v3/src/app/app.ui.macos.ts')
            : frameworkFile('packages/one-v3/src/app/app.macos.native.ts')
          : platform === 'android'
            ? plain
              ? frameworkFile('packages/one-v3/src/app/app.ui.android.ts')
              : frameworkFile('packages/one-v3/src/app/app.android.ts')
            : plain
              ? frameworkFile('packages/one-v3/src/app/app.ui.linux.ts')
              : frameworkFile('packages/one-v3/src/app/app.linux.native.ts')
  const platformSource = (file: string) =>
    JSON.stringify(frameworkFile('packages/one-v3/src/platform/' + file))
  const storage = platformSource(
    plain ? 'storage/index.plain.ios.ts' : 'storage/index.native.ts',
  )
  // an updatable build boots through a module that runs the app either compiled
  // or with an update's changed modules as source
  let moduleUpdates: IOSModuleUpdateBindings | undefined
  if (moduleSource && manifest?.updates?.url && manifest.updates.runtimeVersion) {
    if (defer) throw new Error('module updates need the app to start itself')
    // the bundler names modules by real path, so a symlinked output (macOS
    // /var/folders) would never match the bindings module
    const generated = modulePath(realpathSync(output))
    const bindings = join(generated, 'one-module-update-bindings.ts')
    if (!existsSync(bindings))
      writeFileSync(bindings, 'export const embeddedModules = {}\n')
    moduleUpdates = {
      bindings,
      app: join(generated, 'one-app.tsx'),
      output: generated,
    }
  }
  // an Android app with an update server boots through a module that runs the
  // compiled app or the selected update's source
  const androidUpdates =
    platform === 'android' &&
    !defer &&
    manifest?.updates?.url !== undefined &&
    manifest.updates.runtimeVersion
      ? join(modulePath(realpathSync(output)), 'one-app.tsx')
      : undefined
  const updatable = moduleUpdates !== undefined || androidUpdates !== undefined
  const html = JSON.stringify(frameworkFile('packages/one-v3/src/router/html.apple.ts'))
  const htmlKeyboard = JSON.stringify(
    frameworkFile('packages/one-v3/src/router/html.keyboard.apple.ts'),
  )
  const files = JSON.stringify(frameworkFile('packages/one-v3/src/router/html.files.ts'))
  const domFile = JSON.stringify(
    frameworkFile('packages/one-runtime/src/web/dom-file.ts'),
  )
  const webFeatures =
    platform !== 'windows' && !updatable && !development
      ? scanProjectWebFeatures(projectRoot)
      : { fileInput: true, clipboard: true }
  const needsFilePicker = platform !== 'windows' && webFeatures.fileInput
  const needsClipboard = platform === 'ios' && webFeatures.clipboard
  const documentPicker = !needsFilePicker
    ? undefined
    : platformSource(
        {
          ios: 'document-picker/index.native.ts',
          macos: 'document-picker/index.native.ts',
          linux: 'document-picker/index.linux.ts',
          android: 'document-picker/plain.android.ts',
        }[platform],
      )
  const initialRouteFiles = new Set<string>()
  if ((platform === 'ios' || platform === 'macos') && !moduleUpdates && !development) {
    const rootPage = routeManifest.pages.find((page) => {
      const normalized = page.pattern.replace(/\/\([^)]+\)/g, '') || '/'
      return normalized === '/'
    })
    if (rootPage && !/\.(swift|kt)$/.test(rootPage.file)) {
      initialRouteFiles.add(rootPage.file)
      for (const layout of rootPage.layouts)
        if (!/\.(swift|kt)$/.test(layout.file)) initialRouteFiles.add(layout.file)
    }
  }
  const eagerRoutes = new Map<string, string>()
  const eagerImports: string[] = []
  for (const route of routes) {
    if (!initialRouteFiles.has(route)) continue
    const binding = `__oneInitialRoute${eagerRoutes.size}`
    eagerRoutes.set(route, binding)
    eagerImports.push(
      `import * as ${binding} from ${JSON.stringify(resolve(routerDirectory, route))}`,
    )
  }
  // ahead of the app's css, so every layer there wins over One's
  const appearanceImport =
    plain && (platform === 'ios' || platform === 'android')
      ? `import ${JSON.stringify(frameworkFile('packages/one-v3/src/router/mobileAppearance.css'))}\n`
      : ''
  const setupImport = setup
    ? `import ${JSON.stringify(resolve(projectRoot, setup))}\n`
    : ''
  const nativePages = nativeRoot
    ? bindings.filter(
        (route) =>
          route.language === 'typescript' && !route.layout && !route.path.includes('+'),
      )
    : undefined
  const nativeRouteSources = nativeRoot ? new Set([nativeRoot.file]) : undefined
  if (nativeRoot && nativeRouteSources) {
    const packageDir = swiftPackageDirOf(nativeRoot.file)
    for (const file of swiftFiles.keys())
      if (swiftPackageDirOf(file) !== packageDir) nativeRouteSources.add(file)
  }
  const nativeSource =
    nativePages && nativeRouteSources
      ? `${setupImport}${[...nativeRouteSources].map((file) => `import ${JSON.stringify(file)}`).join('\n')}
${
  nativePages.length
    ? `
import { createNativeOwnedApp } from ${JSON.stringify(frameworkFile('packages/one-v3/src/router/nativeOwnedEntry.tsx'))}
${plain ? '' : `import { NativeViews } from ${JSON.stringify(frameworkFile('packages/one-runtime/src/react-native/native-views.tsx'))}\n`}
${defer ? 'export const start = () => ' : ''}createNativeOwnedApp(${JSON.stringify(platform)}, {
${nativePages
  .map(
    (route) =>
      `  ${JSON.stringify(route.contextKey)}: () => import(${JSON.stringify(route.file)}),`,
  )
  .join('\n')}
}${plain ? '' : ', NativeViews'})`
    : defer
      ? 'export const start = () => {}'
      : ''
}
`
      : undefined
  const source =
    nativeSource ??
    `${appearanceImport}${setupImport}${eagerImports.length ? `${eagerImports.join('\n')}\n` : ''}import { createApp } from ${JSON.stringify(runtime)}
${rootWrapper ? `import RootWrapper from ${JSON.stringify(resolve(projectRoot, rootWrapper))}\n` : ''}
${
  commandFile
    ? `import * as commandFile from ${JSON.stringify(commandFile)}
import { configureCommands, installNativeCommands } from ${JSON.stringify(frameworkFile('packages/one-v3/src/commands/runtime.ts'))}
installNativeCommands(${JSON.stringify(platform)})
configureCommands(commandFile.default, commandFile.menu ?? [], ${platform === 'ios' || platform === 'macos'})`
    : ''
}
${
  platform === 'ios'
    ? needsClipboard
      ? `import { installAppleHTML } from ${html}\ninstallAppleHTML()\n`
      : `import { installAppleVirtualKeyboard } from ${htmlKeyboard}\ninstallAppleVirtualKeyboard()\n`
    : ''
}${
      documentPicker
        ? `import { installNativeFilePicker } from ${files}
installNativeFilePicker(async (options) => {
  const { DocumentPicker } = await import(${documentPicker})
  return DocumentPicker.getDocument(options)
})
`
        : platform !== 'windows'
          ? `import { trackObjectURLs } from ${domFile}
trackObjectURLs()
`
          : ''
    }${warmStart ? `import { Storage } from ${storage}\n` : ''}
${desktopFile ? `import desktop from ${JSON.stringify(desktopFile)}\n` : ''}
${defer ? 'export const start = () => ' : ''}createApp({
  ${platform === 'macos' ? 'platform: "macos",' : ''}
  ${desktopFile ? 'desktop,' : ''}
  routes: {
${routes
  .map((route) => {
    const eager = eagerRoutes.get(route)
    if (eager) return `    ${JSON.stringify(route)}: () => Promise.resolve(${eager}),`
    const sourceFile = resolve(routerDirectory, route)
    let file = sourceFile
    if (/\.(swift|kt)$/.test(route)) {
      file = resolve(output, 'native-routes', route + '.tsx')
      mkdirSync(dirname(file), { recursive: true })
      const contents = route.endsWith('.swift')
        ? swiftRouteSource(
            sourceFile,
            layouts.has(route),
            swiftFiles.get(sourceFile),
            bindings.find((binding) => binding.contextKey === route)?.name,
          )
        : androidKotlinRouteSource(sourceFile)
      if (!existsSync(file) || readFileSync(file, 'utf8') !== contents)
        writeFileSync(file, contents)
    }
    return `    ${JSON.stringify(route)}: () => import(${JSON.stringify(file)}),`
  })
  .join('\n')}
  },
  ${preload ? `preload: ${JSON.stringify(preload)},` : ''}
  manifest: ${JSON.stringify(routeManifest)},
  ${rootWrapper ? 'wrapper: RootWrapper,' : ''}
  ${warmStart ? 'restoreStorage: Storage,' : ''}
  linking: ${JSON.stringify(linking)},
})${platform === 'linux' ? '.catch(globalThis.peachLinuxStartupFailed)' : platform === 'windows' ? '.catch(globalThis.peachWindowsStartupFailed)' : platform === 'android' && !defer ? ".catch((error) => { console.error('One startup failed', error); globalThis.__oneAndroidUpdates?.startupFailed() })" : ''}
`
  const generated = androidUpdates
    ? [
        [androidUpdates, source],
        [
          entry,
          `import { loadAndroidUpdate } from ${JSON.stringify(frameworkFile('packages/one-v3/src/updates/androidUpdate.ts'))}
loadAndroidUpdate(() => import(${JSON.stringify(androidUpdates)}))
`,
        ],
      ]
    : moduleUpdates
      ? [
          [moduleUpdates.app, source],
          [
            entry,
            `import { loadIOSModuleUpdate } from ${JSON.stringify(frameworkFile('packages/one-v3/src/updates/iosModuleUpdate.ts'))}
import { embeddedModules } from ${JSON.stringify(moduleUpdates.bindings)}
loadIOSModuleUpdate(embeddedModules, () => import(${JSON.stringify(moduleUpdates.app)}))
`,
          ],
        ]
      : [[entry, source]]
  // an unchanged file is left alone so the bundler does not rebuild for it
  for (const [file, contents] of generated)
    if (!existsSync(file) || readFileSync(file, 'utf8') !== contents)
      writeFileSync(file, contents)
  return {
    entry,
    options: {
      ...options,
      native,
      alias: {
        ...options.alias,
        native: {
          ...absorbedSafeAreaAliases(projectRoot, 'native'),
          ...options.alias?.native,
        },
        [platform]: {
          ...Object.fromEntries(
            Object.entries(nativeSubpaths(nativeVariant(platform, plain))).map(
              ([specifier, file]) => [
                specifier,
                frameworkFile('packages/one-v3/' + file),
              ],
            ),
          ),
          ...options.alias?.[platform],
          one: appModule,
        },
      },
    },
    schemes,
    routerRoot,
    projectRoutes,
    swiftRoot,
    nativeRoutePackage: rootPackage && swiftPackageId(rootPackage),
    moduleUpdates,
    androidUpdates,
  }
}

function swiftRouteSource(
  file: string,
  layout: boolean,
  bindings?: string,
  routeName?: string,
) {
  const contract = nativeSourceContract(file, readFileSync(file, 'utf8'))
  if (contract.views.length !== 1 || contract.defaultView)
    throw new Error(
      `${file}: a native route must export one view and have no @main entry`,
    )
  const [view] = contract.views
  const generated = bindings && routeName && !view.props.length
  const runtime = frameworkFile('packages/one-v3/src/router/nativeLayout.tsx')
  const props = [
    ...(generated
      ? ['params={params}', 'onNavigate={navigateNativeRoute}']
      : view.props
          .filter(({ name }) => name === 'params' || name === 'onNavigate')
          .map(({ name }) =>
            name === 'params' ? 'params={params}' : 'onNavigate={navigateNativeRoute}',
          )),
    ...(layout ? ['slotName={slotName}'] : []),
    'style={{ flex: 1 }}',
  ].join(' ')
  const component = `<NativeView ${props} />`
  const dependentPackage =
    generated && swiftPackageDirOf(bindings) !== swiftPackageDirOf(file)
  return `${dependentPackage ? `import ${JSON.stringify(file)}\n` : ''}import { ${generated ? 'OneRouteView' + routeName : view.name} as NativeView } from ${JSON.stringify(generated ? bindings : file)}
import { useParams, navigateNativeRoute${layout ? ', NativeLayout' : ''} } from ${JSON.stringify(runtime)}
export default function SwiftRoute() {
  const params = useParams()
  return ${layout ? `<NativeLayout render={(slotName) => ${component}} />` : component}
}
`
}
