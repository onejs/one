import { useLoader } from 'one'
import { UIOverviewLiveShowcase } from '~/features/docs/DocExamples'
import { DocsPageHeader } from '~/features/docs/DocsPageHeader'
import { type DocHeading, DocsRightSidebar } from '~/features/docs/DocsRightSidebar'
import {
  type OverviewCardItem,
  SectionOverviewGrid,
} from '~/features/docs/SectionOverviewGrid'
import { HeadInfo } from '~/features/site/HeadInfo'

const UI_SNIPPET = `import { Link, One, Stack } from 'one'

export default function LibraryScreen() {
  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16 }}>
      <Stack.Screen options={{ title: 'Library' }} />
      <One.UI.Button onClick={() => One.Haptics.impact('light')}>
        Save changes
      </One.UI.Button>
      <Link href="/settings">Open settings</Link>
    </div>
  )
}`

const UI_CARDS: OverviewCardItem[] = [
  {
    id: 'navigation-and-layout',
    title: 'Navigation and layout',
    description: 'Native stack, tab, drawer, split-view, sheet, and transition primitives shared across routes.',
    href: '/docs/components-Stack',
    links: [
      { label: 'Stack', href: '/docs/components-Stack' },
      { label: 'Tabs', href: '/docs/components-Tabs' },
      { label: 'Drawer', href: '/docs/components-Drawer' },
      { label: 'SplitView', href: '/native/split-view' },
      { label: 'Safe Area', href: '/native/safe-area' },
      { label: 'Zoom Transitions', href: '/native/zoom-transitions' },
    ],
  },
  {
    id: 'shared-controls',
    title: 'Shared controls',
    description: 'Cross-platform inputs, dialogs, sheets, menus, VirtualList, Code and Diff, tabs, presence, blur effects, images, and maps.',
    href: '/docs/ui-controls',
    links: [
      { label: 'Form controls', href: '/docs/ui-controls' },
      { label: 'Dialog', href: '/docs/ui-dialog' },
      { label: 'Sheet', href: '/docs/ui-sheet' },
      { label: 'Menu', href: '/docs/ui-menu' },
      { label: 'Popover, Tooltip & Toast', href: '/docs/ui-popover' },
      { label: 'VirtualList', href: '/docs/ui-virtual-list' },
    ],
  },
  {
    id: 'ios-primitives',
    title: 'iOS',
    description: 'Direct SwiftUI and UIKit surfaces for Apple platforms, including Liquid Glass toolbars, charts, and widgets.',
    href: '/native/ios-lists',
    links: [
      { label: 'Lists & Forms', href: '/native/ios-lists' },
      { label: 'Buttons & Toggles', href: '/native/ios-buttons-toggles' },
      { label: 'Presentations & Menus', href: '/native/ios-presentations' },
      { label: 'Charts', href: '/native/ios-charts' },
      { label: 'Pickers', href: '/native/ios-pickers' },
      { label: 'Widgets', href: '/native/ios-widgets' },
    ],
  },
  {
    id: 'android-primitives',
    title: 'Android',
    description: 'Direct Jetpack Compose components, Material menus, icons, and dynamic color tokens.',
    href: '/native/android-compose',
    links: [
      { label: 'Compose', href: '/native/android-compose' },
      { label: 'Menus', href: '/native/android-menu' },
      { label: 'Icons', href: '/native/android-icons' },
      { label: 'Color', href: '/native/android-color' },
    ],
  },
]

const UI_HEADINGS: DocHeading[] = [
  { id: 'live-examples', title: 'Live examples', priority: 2 },
  { id: 'quick-example', title: 'Quick example', priority: 2 },
  ...UI_CARDS.map((card) => ({ id: card.id, title: card.title, priority: 2 })),
]

export const loader = async () => {
  const { renderHighlightedSnippet } = await import('~/features/docs/siteMarkdown')
  return {
    snippet: await renderHighlightedSnippet(UI_SNIPPET, 'tsx', 'app/library.tsx'),
  }
}

export default function UIOverviewPage() {
  const { snippet } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title="UI"
        description="Portable HTML and CSS, shared One.UI controls, and direct iOS and Android UI primitives."
      />
      <DocsPageHeader
        pathname="/ui"
        title="UI"
        description="Write screens in portable HTML and CSS, reach for One.UI for shared controls, and import direct iOS or Android primitives whenever you want platform-specific UI."
      />
      <div id="live-examples" style={{ scrollMarginTop: 96 }}>
        <UIOverviewLiveShowcase />
      </div>
      <div id="quick-example" style={{ scrollMarginTop: 96 }}>
        {snippet}
      </div>
      <SectionOverviewGrid items={UI_CARDS} />
      <DocsRightSidebar headings={UI_HEADINGS} />
    </>
  )
}
