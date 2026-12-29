interface IOSHostSourcesOptions {
  plainIOS: boolean
  linksWebView: boolean
  linksWebGPU: boolean
  linksPhysics: boolean
  linksKtx2: boolean
  linksGameAudio: boolean
  linksVideo: boolean
  linksMedia: boolean
  hasOneKeyboard: boolean
  simulatorTestSession: boolean
  useHostMain: boolean
  markdown: boolean
  sqliteIncludeDir?: string
  drawing: boolean
  headless: boolean
  oneHeaders: string
}

export function iosHostSources(options: IOSHostSourcesOptions) {
  const { plainIOS, hasOneKeyboard } = options
  const sources = [
    'PeachMount',
    'PeachContainerHosts',
    'PeachNativeHandles',
    'PeachReservedRegions',
    'PeachSheet',
    'PeachPopover',
    'PeachSplitView',
    'PeachSwiftUI',
    'PeachTextarea',
    'PeachToolbar',
    ...(options.linksWebView ? ['PeachWebView'] : []),
    'PeachSafeArea',
    'PeachLayerStyle',
    'PeachViewPool',
    'PeachLaunchScreen',
    'PeachImage',
    ...(!plainIOS ? ['PeachTextInput'] : []),
    'PeachKeyboard',
    ...(hasOneKeyboard ? ['PeachKeyboardViews'] : []),
    'PeachSystemBars',
    'PeachAccessibility',
    'PeachFonts',
    'PeachText',
    'PeachTextSelection',
    'PeachFontLoader',
    'PeachNavigation',
    'PeachHeaderSearch',
    'PeachMotion',
    'PeachMenu',
    'PeachSwipeActions',
    'PeachTableList',
    'PeachDrawnRow',
    'PeachEffects',
    'PeachSystemButton',
    'PeachTabs',
    'PeachScroll',
    'PeachGestures',
    'PeachJSC',
    'PeachWorldLibraries',
    ...(options.linksMedia ? ['PeachCamera'] : []),
    'PeachWorldAudio',
    ...(options.linksWebView ? ['PeachIFrame'] : []),
    'PeachPager',
    ...(options.linksVideo ? ['PeachPictureInPicture', 'PeachVideo'] : []),
    'PeachCommit',
    ...(options.linksWebGPU ? ['PeachGPU', 'PeachWorldPlayer'] : []),
    'PeachDevSocket',
    ...(options.simulatorTestSession ? ['PeachSimulatorTestSession'] : []),
    'PeachDiagnostics',
    'PeachProfiler',
    'PeachProfilerOverlay',
    'PeachRenderHighlights',
    ...(!plainIOS ? ['PeachNativeModules'] : []),
    'PeachReactViewController',
    ...(options.useHostMain ? ['host'] : []),
  ]
  return sources.map((source) => ({
    source,
    requires:
      source === 'PeachWebView' || source === 'PeachIFrame'
        ? ['web']
        : source === 'PeachKeyboardViews'
          ? ['OneKeyboard']
          : source === 'PeachGPU' || source === 'PeachWorldPlayer'
            ? ['webgpu']
            : source === 'PeachVideo' || source === 'PeachPictureInPicture'
              ? ['video']
              : source === 'PeachCamera'
                ? ['media']
                : [],
    flags: [
      ...(plainIOS &&
      [
        'PeachImage',
        'PeachFontLoader',
        'PeachJSC',
        'PeachMount',
        'PeachReactViewController',
      ].includes(source)
        ? ['-DPEACH_PLAIN_IOS=1']
        : []),
      ...(source === 'PeachPager' || source === 'PeachEffects' || source === 'PeachJSC'
        ? ['-I' + options.oneHeaders]
        : []),
      ...(source === 'PeachContainerHosts' && hasOneKeyboard
        ? ['-DPEACH_ONE_KEYBOARD=1']
        : []),
      ...(source === 'PeachJSC' && options.markdown ? ['-DPEACH_NATIVE_MARKDOWN=1'] : []),
      ...(source === 'PeachJSC' && plainIOS && options.sqliteIncludeDir
        ? ['-DPEACH_NATIVE_SQLITE=1', '-I' + options.sqliteIncludeDir]
        : []),
      ...(source === 'PeachJSC' && options.drawing ? ['-DPEACH_NATIVE_DRAWING=1'] : []),
      ...(options.linksWebGPU &&
      [
        'PeachJSC',
        'PeachMount',
        'PeachGPU',
        'PeachNavigation',
        'PeachReactViewController',
      ].includes(source)
        ? ['-DPEACH_NATIVE_WEBGPU=1']
        : []),
      ...(source === 'PeachWorldLibraries' && options.linksPhysics
        ? ['-DPEACH_NATIVE_GAME_PHYSICS=1']
        : []),
      ...(source === 'PeachWorldLibraries' && options.linksKtx2
        ? ['-DPEACH_NATIVE_GAME_KTX2=1']
        : []),
      ...(source === 'PeachWorldAudio' && options.linksGameAudio
        ? ['-DPEACH_NATIVE_GAME_AUDIO=1']
        : []),
      ...(source === 'host' && options.headless ? ['-DPEACH_ONE_HEADLESS=1'] : []),
    ],
  }))
}

const IOS_HOST_VARIANT_DEFINES = {
  oneHeadless: 'PEACH_ONE_HEADLESS',
  OneKeyboard: 'PEACH_ONE_KEYBOARD',
  markdown: 'PEACH_NATIVE_MARKDOWN',
  drawing: 'PEACH_NATIVE_DRAWING',
  webgpu: 'PEACH_NATIVE_WEBGPU',
  physics: 'PEACH_NATIVE_GAME_PHYSICS',
  ktx2: 'PEACH_NATIVE_GAME_KTX2',
  gameAudio: 'PEACH_NATIVE_GAME_AUDIO',
} as const

const IOS_HOST_VARIANT_DEFINE_NAMES = Object.values(IOS_HOST_VARIANT_DEFINES)

const IOS_HOST_VARIANT_CONDITION_PATTERN = new RegExp(
  `\\b(?:ONE_GROUP_\\w+|${IOS_HOST_VARIANT_DEFINE_NAMES.join('|')})\\b`,
  'g',
)

export function isIOSHostVariantFlag(flag: string): boolean {
  if (flag.startsWith('-DONE_GROUP_')) return true
  return IOS_HOST_VARIANT_DEFINE_NAMES.some(
    (name) => flag === `-D${name}` || flag.startsWith(`-D${name}=`),
  )
}

export function iosHostLinkVariants(
  contents: string,
  groups: readonly string[],
  requires: string[],
) {
  const flags = new Map<string, string>(
    groups.map((group) => [group, 'ONE_GROUP_' + group.toUpperCase()]),
  )
  for (const [name, define] of Object.entries(IOS_HOST_VARIANT_DEFINES)) {
    flags.set(name, define)
  }
  const conditionLines = contents.match(/^\s*#(?:if|ifdef|ifndef|elif)\b[^\n]*/gm) ?? []
  const used = new Set(
    conditionLines.flatMap(
      (line) => line.match(IOS_HOST_VARIANT_CONDITION_PATTERN) ?? [],
    ),
  )
  const inputs = [...flags].filter(
    ([name, flag]) => !requires.includes(name) && used.has(flag),
  )
  const variants = inputs.reduce<string[][]>(
    (sets, [name]) => [...sets, ...sets.map((set) => [...set, name])],
    [requires],
  )
  return variants.map((requires) => ({
    requires,
    excludes: inputs.map(([name]) => name).filter((name) => !requires.includes(name)),
    flags: requires.map((name) => `-D${flags.get(name)}=1`),
  }))
}
