export type DocSectionId = 'docs' | 'ui' | 'api' | 'cli' | 'guides'

export type DocPageLink = {
  title: string
  route: string
  pending?: boolean
}

export type DocNavGroup = {
  title?: string
  pages: DocPageLink[]
}

export type DocSection = {
  id: DocSectionId
  label: string
  href: string
  groups: DocNavGroup[]
  defaultOpenGroups?: 'all' | number
}

export const DOC_SECTIONS: readonly DocSection[] = [
  {
    id: 'docs',
    label: 'Docs',
    href: '/docs/introduction',
    defaultOpenGroups: 'all',
    groups: [
      {
        pages: [
          { title: 'Introduction', route: '/docs/introduction' },
          { title: 'Quick start', route: '/docs/quick-start' },
          { title: 'Benchmarks', route: '/docs/benchmarks' },
          { title: 'Status', route: '/docs/status' },
        ],
      },
      {
        title: 'Core model',
        pages: [
          { title: 'How the runtime works', route: '/docs/runtime' },
          { title: 'App model and One UI', route: '/docs/app-model' },
          { title: 'CSS: The Good Parts', route: '/docs/css-the-good-parts' },
          { title: 'Styling reference', route: '/docs/styling-reference' },
          { title: 'Styling', route: '/docs/styling' },
          { title: 'Data and sync', route: '/docs/data' },
          { title: 'Routing', route: '/docs/routing' },
          { title: 'Layouts', route: '/docs/routing-layouts' },
          { title: 'Render modes', route: '/docs/render-modes' },
          { title: 'Loaders', route: '/docs/routing-loader' },
          { title: 'Server Components', route: '/docs/server-components' },
          { title: 'API routes', route: '/docs/routing-api-routes' },
          { title: 'Middlewares', route: '/docs/routing-middlewares' },
          { title: 'Typed routes', route: '/docs/routing-typed-routes' },
          { title: 'Markdown with components', route: '/docs/markdown' },
        ],
      },
      {
        title: 'Graphics and 3D',
        pages: [
          { title: 'Graphics', route: '/docs/graphics' },
          { title: '3D and games', route: '/docs/game' },
          { title: 'Game rendering', route: '/docs/game-rendering' },
          { title: 'Game systems', route: '/docs/game-systems' },
          { title: 'Stage and skins', route: '/docs/stage-and-skins' },
          { title: 'WebGPU', route: '/native/webgpu' },
        ],
      },
      {
        title: 'Platforms',
        pages: [
          { title: 'Capabilities overview', route: '/docs/native' },
          { title: 'Platform support', route: '/native/platform-support' },
          { title: 'Desktop apps', route: '/docs/guides-desktop-native' },
          { title: 'Android builds', route: '/docs/guides-android-native' },
          { title: 'Swift and Kotlin', route: '/docs/native-source' },
          { title: 'Native source events', route: '/docs/native-source-events' },
          { title: 'Native source payloads', route: '/docs/native-source-payloads' },
        ],
      },
    ],
  },
  {
    id: 'ui',
    label: 'UI',
    href: '/ui',
    defaultOpenGroups: 2,
    groups: [
      {
        pages: [{ title: 'UI overview', route: '/ui' }],
      },
      {
        title: 'Navigation and layout',
        pages: [
          { title: 'Stack', route: '/docs/components-Stack' },
          { title: 'Tabs', route: '/docs/components-Tabs' },
          { title: 'Drawer', route: '/docs/components-Drawer' },
          { title: 'SplitView', route: '/native/split-view' },
          { title: 'Link', route: '/docs/components-Link' },
          { title: 'Slot', route: '/docs/components-Slot' },
          { title: 'Safe Area', route: '/native/safe-area' },
          { title: 'Adaptive Layout', route: '/native/adaptive-layout' },
          { title: 'Presentations', route: '/docs/components-Presentations' },
          { title: 'Zoom Transitions', route: '/native/zoom-transitions' },
          { title: 'Scroll Behavior', route: '/docs/components-ScrollBehavior' },
        ],
      },
      {
        title: 'Shared controls',
        pages: [
          { title: 'Form controls', route: '/docs/ui-controls' },
          { title: 'Dialog', route: '/docs/ui-dialog' },
          { title: 'Sheet', route: '/docs/ui-sheet' },
          { title: 'Menu', route: '/docs/ui-menu' },
          { title: 'Popover, Tooltip, and Toast', route: '/docs/ui-popover' },
          { title: 'VirtualList', route: '/docs/ui-virtual-list' },
          { title: 'Tabs, Presence, and Glass', route: '/docs/ui-disclosure' },
          { title: 'Code and Diff', route: '/docs/ui-code' },
          { title: 'Image', route: '/native/image' },
          { title: 'Icons', route: '/native/icons' },
          { title: 'Text Input', route: '/native/text-input' },
          { title: 'Effects', route: '/native/effects' },
          { title: 'Gradients', route: '/native/gradients' },
          { title: 'Fonts', route: '/native/fonts' },
          { title: 'Map', route: '/native/map' },
          { title: 'Pager', route: '/native/ui-pager' },
          { title: 'Portal', route: '/native/portal' },
          { title: 'Picture in Picture', route: '/native/picture-in-picture' },
          { title: 'Toolbar and Menus', route: '/native/toolbar' },
        ],
      },
      {
        title: 'iOS',
        pages: [
          { title: 'Color', route: '/native/ios-color' },
          { title: 'Stacks', route: '/native/ios-stacks' },
          { title: 'Lists and Forms', route: '/native/ios-lists' },
          { title: 'Groups', route: '/native/ios-groups' },
          { title: 'Buttons and Toggles', route: '/native/ios-buttons-toggles' },
          { title: 'Pickers', route: '/native/ios-pickers' },
          { title: 'Text and Fields', route: '/native/ios-text-fields' },
          { title: 'Progress and Gauges', route: '/native/ios-progress-gauges' },
          { title: 'Presentations and Menus', route: '/native/ios-presentations' },
          { title: 'Navigation and Toolbar', route: '/native/ios-navigation' },
          { title: 'Tabs and Pager', route: '/native/ios-tabs-pager' },
          { title: 'Charts', route: '/native/ios-charts' },
          { title: 'Media and Empty States', route: '/native/ios-media' },
          { title: 'Animators', route: '/native/ios-animators' },
          { title: 'Store Views', route: '/native/ios-store' },
          { title: 'Widgets and Live Activities', route: '/native/ios-widgets' },
        ],
      },
      {
        title: 'Android',
        pages: [
          { title: 'Compose', route: '/native/android-compose' },
          { title: 'Icons', route: '/native/android-icons' },
          { title: 'Color', route: '/native/android-color' },
        ],
      },
    ],
  },
  {
    id: 'api',
    label: 'API',
    href: '/apis',
    defaultOpenGroups: 2,
    groups: [
      {
        pages: [
          { title: 'API overview', route: '/apis' },
          { title: 'Apple SDK Reference', route: '/ios-reference' },
        ],
      },
      {
        title: 'App and lifecycle',
        pages: [
          { title: 'App State, Keyboard, and Focus', route: '/native/app-state' },
          { title: 'Updates (OTA)', route: '/native/updates' },
          { title: 'Profiler', route: '/native/profiler' },
          { title: 'App Info', route: '/native/app-info' },
          { title: 'App Icon', route: '/native/app-icon' },
          { title: 'App Intents', route: '/native/app-intents' },
          { title: 'Launch Screen', route: '/native/launch-screen' },
          { title: 'Quick Actions', route: '/native/quick-actions' },
          { title: 'Background Tasks', route: '/native/background-tasks' },
          { title: 'Background Work', route: '/native/background-computation' },
          { title: 'Keep Awake', route: '/native/keep-awake' },
          { title: 'Store Review', route: '/native/store-review' },
        ],
      },
      {
        title: 'Data and storage',
        pages: [
          { title: 'Database', route: '/native/database' },
          { title: 'Storage', route: '/native/storage' },
          { title: 'SecureStore', route: '/native/secure-store' },
          { title: 'Protected Store', route: '/native/protected-store' },
          { title: 'FileSystem', route: '/native/file-system' },
        ],
      },
      {
        title: 'Media and camera',
        pages: [
          { title: 'Camera preview', route: '/native/camera' },
          { title: 'Photo Library', route: '/native/photo-library' },
          { title: 'ImagePicker', route: '/native/image-picker' },
          { title: 'Image Manipulator', route: '/native/image-manipulator' },
          { title: 'Audio', route: '/native/audio' },
          { title: 'Speech', route: '/native/speech' },
          { title: 'Speech Synthesis', route: '/native/speech-synthesis' },
          { title: 'Document camera', route: '/native/document-camera' },
          { title: 'Data scanner', route: '/native/data-scanner' },
        ],
      },
      {
        title: 'Device and sensors',
        pages: [
          { title: 'Haptics', route: '/native/haptics' },
          { title: 'Device', route: '/native/device' },
          { title: 'Battery', route: '/native/battery' },
          { title: 'Brightness', route: '/native/brightness' },
          { title: 'Network', route: '/native/network' },
          { title: 'Screen Orientation', route: '/native/screen-orientation' },
          { title: 'Screen Capture', route: '/native/screen-capture' },
          { title: 'Motion Sensors', route: '/native/motion' },
          { title: 'Gestures and Animation', route: '/native/gestures-and-animation' },
          { title: 'Barometer', route: '/native/barometer' },
          { title: 'Light Sensor', route: '/native/light-sensor' },
          { title: 'Pedometer', route: '/native/pedometer' },
          { title: 'Location', route: '/native/location' },
          { title: 'Geofencing', route: '/native/geofencing' },
          { title: 'Map Services', route: '/native/map-services' },
        ],
      },
      {
        title: 'Identity and commerce',
        pages: [
          { title: 'Passkeys', route: '/native/passkeys' },
          { title: 'Sign in with Apple', route: '/native/auth' },
          { title: 'Local Authentication', route: '/native/local-authentication' },
          { title: 'Crypto', route: '/native/crypto' },
          { title: 'Device Attestation', route: '/native/device-attestation' },
          { title: 'Purchases', route: '/native/purchases' },
          { title: 'App Tracking Permission', route: '/native/app-tracking' },
        ],
      },
      {
        title: 'System and sharing',
        pages: [
          { title: 'LanguageModel (On-device AI)', route: '/native/language-model' },
          { title: 'Notifications', route: '/native/notifications' },
          { title: 'Clipboard', route: '/native/clipboard' },
          { title: 'Share', route: '/native/share' },
          { title: 'Share Target', route: '/native/share-target' },
          { title: 'Browser', route: '/native/browser' },
          { title: 'Open URL and Settings', route: '/native/open-url' },
          { title: 'Contacts', route: '/native/contacts' },
          { title: 'Contact viewer', route: '/native/contact-ui' },
          { title: 'Calendar', route: '/native/calendar' },
          { title: 'DocumentPicker', route: '/native/document-picker' },
          { title: 'MessageUI', route: '/native/message-ui' },
          { title: 'Print', route: '/native/print' },
          { title: 'Localization', route: '/native/localization' },
        ],
      },
      {
        title: 'Router hooks',
        pages: [
          { title: 'useRouter', route: '/docs/hooks-useRouter' },
          { title: 'usePathname', route: '/docs/hooks-usePathname' },
          { title: 'useParams', route: '/docs/hooks-useParams' },
          { title: 'useSearchParams', route: '/docs/hooks-useSearchParams' },
          { title: 'useSegments', route: '/docs/hooks-useSegments' },
          { title: 'useLoader', route: '/docs/hooks-useLoader' },
          { title: 'useLoaderState', route: '/docs/hooks-useLoaderState' },
          { title: 'useNavigation', route: '/docs/hooks-useNavigation' },
          { title: 'useFocusEffect', route: '/docs/hooks-useFocusEffect' },
          { title: 'useIsFocused', route: '/docs/hooks-useIsFocused' },
          { title: 'useBlocker', route: '/docs/hooks-useBlocker' },
          { title: 'useActiveParams', route: '/docs/hooks-useActiveParams' },
          { title: 'useMatches', route: '/docs/hooks-useMatches' },
          { title: 'useStack', route: '/docs/hooks-useStack' },
          { title: 'useTabs', route: '/docs/hooks-useTabs' },
          { title: 'useDrawer', route: '/docs/hooks-useDrawer' },
          { title: 'useHeaderHeight', route: '/docs/hooks-useHeaderHeight' },
          { title: 'useLinkTo', route: '/docs/hooks-useLinkTo' },
          { title: 'useScrollGroup', route: '/docs/hooks-useScrollGroup' },
          { title: 'useSitemap', route: '/docs/hooks-useSitemap' },
          { title: 'useServerHeadInsertion', route: '/docs/hooks-useServerHeadInsertion' },
        ],
      },
      {
        title: 'Router helpers',
        pages: [
          { title: 'Head', route: '/docs/components-Head' },
          { title: 'Redirect', route: '/docs/components-Redirect' },
          { title: 'Protected', route: '/docs/components-Protected' },
          { title: 'redirect', route: '/docs/helpers-redirect' },
          { title: 'href', route: '/docs/helpers-href' },
          { title: 'getURL', route: '/docs/helpers-getURL' },
          { title: 'isResponse', route: '/docs/helpers-isResponse' },
          { title: 'setResponseHeaders', route: '/docs/helpers-setResponseHeaders' },
          { title: 'serverData', route: '/docs/helpers-serverData' },
          { title: 'watchFile', route: '/docs/helpers-watchFile' },
        ],
      },
    ],
  },
  {
    id: 'cli',
    label: 'CLI',
    href: '/docs/cli',
    defaultOpenGroups: 'all',
    groups: [
      {
        pages: [
          { title: 'CLI overview', route: '/docs/cli' },
          { title: 'Configuration', route: '/docs/configuration' },
          { title: 'Environment', route: '/docs/environment' },
        ],
      },
      {
        title: 'Commands',
        pages: [
          { title: 'one dev', route: '/docs/one-dev' },
          { title: 'one build', route: '/docs/one-build' },
          { title: 'one serve', route: '/docs/one-serve' },
        ],
      },
      {
        title: 'Quality and agents',
        pages: [
          { title: 'TypeScript and one check', route: '/docs/typescript' },
          { title: 'Testing, verification, and MCP', route: '/docs/testing' },
          { title: 'Dev tools, profiling, and concurrency', route: '/docs/dev-tools' },
        ],
      },
    ],
  },
  {
    id: 'guides',
    label: 'Guides',
    href: '/docs/guides',
    defaultOpenGroups: 'all',
    groups: [
      {
        pages: [{ title: 'All guides', route: '/docs/guides' }],
      },
      {
        title: 'Shipping and native',
        pages: [
          { title: 'Deployment', route: '/docs/guides-deployment' },
          { title: 'Over-the-air updates', route: '/docs/guides-ota-updates' },
          { title: 'iOS builds', route: '/docs/guides-ios-native' },
          { title: 'Calling iOS SDK APIs', route: '/docs/guides-ios-apis' },
          { title: 'Android builds', route: '/docs/guides-android-native' },
          { title: 'Calling Android SDK APIs', route: '/docs/guides-android-apis' },
          { title: 'Desktop apps', route: '/docs/guides-desktop-native' },
          { title: 'Calling GNOME APIs on Linux', route: '/docs/guides-linux-apis' },
        ],
      },
      {
        title: 'Styling and UI',
        pages: [
          { title: 'CSS: The Good Parts', route: '/docs/css-the-good-parts' },
          { title: 'CSS and Tailwind v4', route: '/docs/guides-css' },
          { title: 'Light and Dark mode', route: '/docs/guides-dark-mode' },
          { title: 'Native iOS UI and Liquid Glass', route: '/docs/guides-ios-ui-liquid-glass' },
          { title: 'Graphics, 2D Canvas, and 3D', route: '/docs/guides-graphics-and-3d' },
          { title: 'Camera effects', route: '/docs/guides-camera-effects' },
          { title: 'Images and ?imagedata', route: '/docs/guides-images' },
          { title: 'Dynamic OpenGraph images', route: '/docs/guides-open-graph' },
        ],
      },
      {
        title: 'Data and performance',
        pages: [
          { title: 'Local-first data and SQLite', route: '/docs/guides-local-first-data' },
          { title: 'Background workers and profiling', route: '/docs/guides-background-and-profiling' },
          { title: 'Incremental Static Regeneration', route: '/docs/guides-isr' },
          { title: 'Skew protection', route: '/docs/guides-skew-protection' },
        ],
      },
      {
        title: 'Routing and security',
        pages: [
          { title: 'Deep linking', route: '/docs/guides-deep-linking' },
          { title: 'Headless web navigators', route: '/docs/guides-headless-web' },
          { title: 'Loader redirects', route: '/docs/guides-loader-redirects' },
          { title: 'Authentication and passkeys', route: '/docs/guides-authentication' },
        ],
      },
      {
        title: 'Quality and migration',
        pages: [
          { title: 'Testing, verification, and agents', route: '/docs/guides-testing-and-agents' },
          { title: 'Upgrade from v2', route: '/docs/upgrade' },
          { title: 'Coming from Expo', route: '/native/migrating-to-one' },
          { title: 'FAQ', route: '/docs/faq' },
          { title: 'Common issues', route: '/docs/common-issues' },
        ],
      },
    ],
  },
]

const routeIndex = new Map<
  string,
  { section: DocSection; groupTitle?: string; page: DocPageLink }
>()

for (const section of DOC_SECTIONS) {
  for (const group of section.groups) {
    for (const page of group.pages) {
      if (!routeIndex.has(page.route)) {
        routeIndex.set(page.route, { section, groupTitle: group.title, page })
      }
    }
  }
}

export function getSectionForPath(pathname: string): DocSection {
  const clean = pathname.replace(/\/+$/, '') || '/'
  const exact = routeIndex.get(clean)
  if (exact) return exact.section
  if (clean.startsWith('/ui')) return DOC_SECTIONS.find((s) => s.id === 'ui')!
  if (clean.startsWith('/apis') || clean.startsWith('/ios-reference') || clean === '/native') {
    return DOC_SECTIONS.find((s) => s.id === 'api')!
  }
  if (clean.startsWith('/native/')) {
    return DOC_SECTIONS.find((s) => s.id === 'api')!
  }
  return DOC_SECTIONS[0]
}

export function getPageLocation(pathname: string) {
  const clean = pathname.replace(/\/+$/, '') || '/'
  const entry = routeIndex.get(clean)
  if (entry) return entry
  return { section: getSectionForPath(clean), groupTitle: undefined, page: undefined }
}

export function getSectionPages(section: DocSection): DocPageLink[] {
  return section.groups.flatMap((g) => g.pages).filter((p) => !p.pending)
}

export function isDocsAreaPath(pathname: string): boolean {
  return (
    pathname.startsWith('/docs') ||
    pathname.startsWith('/native') ||
    pathname.startsWith('/ui') ||
    pathname.startsWith('/apis') ||
    pathname.startsWith('/ios-reference')
  )
}

export type PlatformBadge = 'iOS' | 'Android' | 'macOS' | 'Linux' | 'Web'

export function getPlatformBadges(pathname: string): PlatformBadge[] | null {
  const clean = pathname.replace(/\/+$/, '')
  if (clean.startsWith('/native/ios-')) return ['iOS']
  if (clean.startsWith('/native/android-')) return ['Android']
  if (clean === '/native/updates') return ['iOS']
  if (
    clean === '/native/auth' ||
    clean === '/native/app-intents' ||
    clean === '/native/app-tracking' ||
    clean === '/native/data-scanner' ||
    clean === '/native/document-camera' ||
    clean === '/native/message-ui' ||
    clean === '/native/contact-ui' ||
    clean === '/native/profiler' ||
    clean === '/native/share-target' ||
    clean === '/native/split-view' ||
    clean === '/native/toolbar' ||
    clean === '/native/zoom-transitions' ||
    clean === '/native/quick-actions'
  ) {
    return ['iOS']
  }
  if (clean === '/native/language-model') {
    return ['iOS', 'macOS', 'Android']
  }
  if (clean === '/native/purchases') {
    return ['iOS', 'Android']
  }
  if (clean === '/native/text-input') {
    return ['iOS', 'Web']
  }
  if (clean === '/native/portal') {
    return ['iOS', 'Android', 'Linux', 'Web']
  }
  if (clean === '/native/passkeys') {
    return ['iOS', 'macOS', 'Android', 'Web']
  }
  if (clean === '/native/webgpu') return ['iOS', 'macOS', 'Android', 'Linux', 'Web']
  if (clean === '/native/database' || clean === '/native/storage' || clean === '/native/secure-store' || clean === '/native/file-system' || clean === '/native/crypto') {
    return ['iOS', 'Android', 'macOS', 'Web']
  }
  if (
    clean === '/native/app-state' ||
    clean === '/native/background-computation' ||
    clean === '/native/gestures-and-animation' ||
    clean === '/native/image' ||
    clean === '/native/icons' ||
    clean === '/native/effects' ||
    clean === '/native/gradients' ||
    clean === '/native/fonts' ||
    clean === '/native/safe-area' ||
    clean === '/native/adaptive-layout'
  ) {
    return ['iOS', 'Android', 'macOS', 'Linux', 'Web']
  }
  if (clean.startsWith('/native/') && clean !== '/native/migrating-to-one' && clean !== '/native/platform-support') {
    return ['iOS', 'Android']
  }
  return null
}
