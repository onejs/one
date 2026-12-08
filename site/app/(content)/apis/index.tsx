import { useLoader } from 'one'
import { DocsPageHeader } from '~/features/docs/DocsPageHeader'
import { type DocHeading, DocsRightSidebar } from '~/features/docs/DocsRightSidebar'
import {
  type OverviewCardItem,
  SectionOverviewGrid,
} from '~/features/docs/SectionOverviewGrid'
import { HeadInfo } from '~/features/site/HeadInfo'

const API_SNIPPET = `import { One, useRouter } from 'one'

export function UpdateButton() {
  const router = useRouter()

  async function checkForUpdates() {
    const update = await One.Updates.check()
    if (update.type === 'available') {
      await One.Updates.fetch()
      await One.Updates.reload()
    }
    One.Haptics.impact('medium')
    router.push('/settings')
  }

  return (
    <One.UI.Button onClick={() => void checkForUpdates()}>
      Check for updates
    </One.UI.Button>
  )
}`

const API_CARDS: OverviewCardItem[] = [
  {
    id: 'app-and-lifecycle',
    title: 'App and lifecycle',
    description: 'App state, keyboard and focus, signed over-the-air updates, runtime profiling, App Intents, and background workers.',
    href: '/native/app-state',
    links: [
      { label: 'App State & Keyboard', href: '/native/app-state' },
      { label: 'Updates (OTA)', href: '/native/updates' },
      { label: 'Profiler', href: '/native/profiler' },
      { label: 'Background Work', href: '/native/background-computation' },
      { label: 'App Intents', href: '/native/app-intents' },
      { label: 'App Info', href: '/native/app-info' },
    ],
  },
  {
    id: 'data-and-storage',
    title: 'Data and storage',
    description: 'Embedded SQLite databases, key-value storage, Keychain/Keystore secrets, and file system access.',
    href: '/native/database',
    links: [
      { label: 'Database', href: '/native/database' },
      { label: 'Storage', href: '/native/storage' },
      { label: 'SecureStore', href: '/native/secure-store' },
      { label: 'Protected Store', href: '/native/protected-store' },
      { label: 'FileSystem', href: '/native/file-system' },
    ],
  },
  {
    id: 'media-and-camera',
    title: 'Media and camera',
    description: 'Live camera preview, photo library, image editing, audio playback, speech recognition, and scanning.',
    href: '/native/camera',
    links: [
      { label: 'Camera', href: '/native/camera' },
      { label: 'Photo Library', href: '/native/photo-library' },
      { label: 'ImagePicker', href: '/native/image-picker' },
      { label: 'Audio', href: '/native/audio' },
      { label: 'Speech', href: '/native/speech' },
      { label: 'Data Scanner', href: '/native/data-scanner' },
    ],
  },
  {
    id: 'device-and-sensors',
    title: 'Device and sensors',
    description: 'Haptics, network reachability, battery, brightness, orientation, motion sensors, location, and map search.',
    href: '/native/haptics',
    links: [
      { label: 'Haptics', href: '/native/haptics' },
      { label: 'Network', href: '/native/network' },
      { label: 'Device', href: '/native/device' },
      { label: 'Location', href: '/native/location' },
      { label: 'Map Services', href: '/native/map-services' },
      { label: 'Gestures & Values', href: '/native/gestures-and-animation' },
    ],
  },
  {
    id: 'identity-and-commerce',
    title: 'Identity and commerce',
    description: 'Passkeys, Sign in with Apple, Face ID and biometrics, WebCrypto, device attestation, and StoreKit 2 or Play Billing purchases.',
    href: '/native/passkeys',
    links: [
      { label: 'Passkeys', href: '/native/passkeys' },
      { label: 'Local Auth', href: '/native/local-authentication' },
      { label: 'Sign in with Apple', href: '/native/auth' },
      { label: 'Crypto', href: '/native/crypto' },
      { label: 'Device Attestation', href: '/native/device-attestation' },
      { label: 'Purchases', href: '/native/purchases' },
    ],
  },
  {
    id: 'system-and-sharing',
    title: 'System and sharing',
    description: 'On-device AI LanguageModel, push and local notifications, clipboard, share sheet, iOS Share Extension drafts, contacts, and calendar.',
    href: '/native/language-model',
    links: [
      { label: 'LanguageModel', href: '/native/language-model' },
      { label: 'Notifications', href: '/native/notifications' },
      { label: 'Clipboard', href: '/native/clipboard' },
      { label: 'Share', href: '/native/share' },
      { label: 'Share Target', href: '/native/share-target' },
      { label: 'DocumentPicker', href: '/native/document-picker' },
    ],
  },
  {
    id: 'router-hooks-and-helpers',
    title: 'Router hooks and helpers',
    description: 'Typed navigation, route params, loaders, focus effects, server helpers, and response utilities.',
    href: '/docs/hooks-useRouter',
    links: [
      { label: 'useRouter', href: '/docs/hooks-useRouter' },
      { label: 'useLoader', href: '/docs/hooks-useLoader' },
      { label: 'useParams', href: '/docs/hooks-useParams' },
      { label: 'useSearchParams', href: '/docs/hooks-useSearchParams' },
      { label: 'redirect', href: '/docs/helpers-redirect' },
      { label: 'href', href: '/docs/helpers-href' },
    ],
  },
  {
    id: 'apple-sdk-reference',
    title: 'Apple SDK Reference',
    description: 'Browse every Apple framework and Swift type available directly from TypeScript via one/ios/*.',
    href: '/ios-reference',
    links: [
      { label: 'Browse iOS Frameworks', href: '/ios-reference' },
      { label: 'Calling iOS SDKs guide', href: '/docs/guides-ios-apis' },
      { label: 'Platform Support Matrix', href: '/native/platform-support' },
    ],
  },
]

const API_HEADINGS: DocHeading[] = [
  { id: 'quick-example', title: 'Quick example', priority: 2 },
  ...API_CARDS.map((card) => ({ id: card.id, title: card.title, priority: 2 })),
]

export const loader = async () => {
  const { renderHighlightedSnippet } = await import('~/features/docs/siteMarkdown')
  return {
    snippet: await renderHighlightedSnippet(API_SNIPPET, 'tsx', 'components/UpdateButton.tsx'),
  }
}

export default function APIsOverviewPage() {
  const { snippet } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title="API"
        description="Reference for the One.* global API, router hooks and helpers, and direct Apple SDK bindings."
      />
      <DocsPageHeader
        pathname="/apis"
        title="API"
        description="Everything ships behind one import. Access updates, SQLite, camera, sensors, biometrics, notifications, and typed routing without installing separate packages."
      />
      <div id="quick-example" style={{ scrollMarginTop: 96 }}>
        {snippet}
      </div>
      <SectionOverviewGrid items={API_CARDS} />
      <DocsRightSidebar headings={API_HEADINGS} />
    </>
  )
}
