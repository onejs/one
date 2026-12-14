import { Link, style } from 'one'
import { Tooltip } from 'one/ui'
import { useEffect, useState } from 'react'
import { Button } from '~/components/Button'
import { AlphaBadge } from '~/components/TopNav'
import { HomepageBenchmarkHighlights } from '~/features/benchmarks/DenseBenchmarkShowcase'
import { OneWordmark } from '~/features/brand/Logo'
import { BrandMark } from '~/features/icons/BrandMarks'
import {
  AgentsArt,
  ControlsArt,
  DirectivesArt,
  MigrateArt,
  RenderModesArt,
  UpdatesArt,
} from '~/features/site/HomeTileArt'
import { copyToClipboard } from '~/features/docs/useClipboard'
import { resolveSiteOrigin, SITE_CONFIG } from '~/features/siteConfig'
import {
  HomeDemoProvider,
  HomeLiveExamplesGrid,
  InteractiveHeroStack,
} from '~/features/examples/HeroShowcase'
import { ContainerSm } from '~/features/site/Containers'
import { HeadInfo } from '~/features/site/HeadInfo'
import { col, row } from '~/features/site/styles'
import { ToggleThemeButton } from '~/features/theme/ThemeToggleButton'

const INK = 'var(--hero-ink)'
const TEXT = 'var(--hero-text)'

const heroOuter = style(col, {
  paddingTop: { default: 12, gtSm: 8 },
})

const heroCol = style(col, {
  gap: { default: 12, sm: 10 },
  paddingTop: { default: 56, sm: 36 },
  paddingBottom: { default: 4, sm: 0 },
  maxWidth: { gtLg: 492 },
})

const heroH1 = style({
  fontFamily: 'var(--font-display)',
  fontSize: { default: 39, sm: 26 },
  lineHeight: { default: '44px', sm: '31px' },
  letterSpacing: { default: -0.8, sm: -0.45 },
  fontWeight: 700,
  color: INK,
  margin: 0,
})

const heroBody = style({
  fontFamily: 'var(--font-body)',
  fontSize: { default: 18, sm: 16.5 },
  lineHeight: { default: '26px', sm: '23.5px' },
  fontWeight: 400,
  color: TEXT,
  maxWidth: 484,
  margin: 0,
})

const ctaRow = style(row, {
  gap: { default: 10, sm: 8 },
  alignItems: 'center',
  marginTop: { default: 8, sm: 12 },
  flexWrap: 'wrap',
})

const darkPillText = style({
  color: 'var(--button-solid-ink)',
  fontWeight: 600,
  fontSize: 14.5,
  lineHeight: '19px',
  letterSpacing: -0.1,
})

const navGhostText = style({
  fontFamily: 'var(--font-body)',
  fontWeight: 500,
  fontSize: 14,
  lineHeight: '18px',
  color: TEXT,
})

const navSolidText = style({
  fontFamily: 'var(--font-body)',
  fontWeight: 600,
  fontSize: 14,
  lineHeight: '18px',
  color: 'var(--button-solid-ink)',
})

const headerRow = style(row, {
  justifyContent: 'space-between',
  marginBottom: 7,
  alignItems: 'center',
})

const headerRight = style(row, {
  justifyContent: 'center',
  flexDirection: 'row-reverse',
  gap: { default: 14, sm: 6 },
  alignItems: 'center',
})

const headerButtons = style(row, {
  alignItems: 'center',
  gap: 8,
  justifyContent: { sm: 'center' },
})

const themeWrap = style({
  marginLeft: { sm: 4 },
})

const hideSm = style({
  display: { sm: 'none' },
})

const bentoWrap = style(col, {
  paddingTop: { default: 12, lg: 18 },
  paddingBottom: { default: 40, sm: 24 },
})

const sectionCol = style(col, {
  gap: 20,
  paddingBlock: { default: 72, sm: 44 },
})

const sectionHead = style(col, {
  gap: 12,
  maxWidth: 720,
})

const sectionH2 = style({
  fontFamily: 'var(--font-display)',
  fontSize: { default: 36, sm: 27 },
  lineHeight: { default: '41px', sm: '32px' },
  letterSpacing: { default: -1, sm: -0.7 },
  fontWeight: 700,
  color: 'var(--color12)',
  margin: 0,
})

const sectionLead = style({
  fontFamily: 'var(--font-body)',
  fontSize: { default: 18, sm: 16.5 },
  lineHeight: { default: '27px', sm: '25px' },
  color: 'var(--color11)',
  margin: 0,
})

const sectionBody = style(col, {
  marginTop: 8,
  gap: 24,
})

const statCell = style(col, {
  padding: { default: 26, sm: 20 },
  gap: 6,
})

const statValue = style({
  fontFamily: 'var(--font-heading)',
  fontSize: { default: 44, sm: 34 },
  lineHeight: { default: '46px', sm: '36px' },
  letterSpacing: -1.6,
  fontWeight: 600,
  fontVariantNumeric: 'tabular-nums',
  whiteSpace: 'nowrap',
  color: 'var(--color12)',
})

const statLabel = style({
  fontFamily: 'var(--font-body)',
  fontSize: 14.5,
  lineHeight: '21px',
  color: 'var(--color11)',
})

const proofValue = style({
  fontFamily: 'var(--font-heading)',
  fontSize: { default: 32, sm: 28 },
  lineHeight: { default: '36px', sm: '32px' },
  letterSpacing: -1.1,
  fontWeight: 600,
  fontVariantNumeric: 'tabular-nums',
  color: 'var(--color12)',
})

const codePre = style({
  margin: 0,
  padding: 22,
  fontFamily: 'var(--font-mono)',
  fontSize: 13.5,
  lineHeight: '22px',
  whiteSpace: 'pre',
  overflowX: 'auto',
  flex: 1,
})

const copyTrigger = style(row, {
  cursor: 'pointer',
  height: { default: 42, sm: 38 },
  paddingInline: { default: 16, sm: 14 },
  color: INK,
  backgroundColor: {
    default: 'var(--button-ghost)',
    hover: 'var(--button-ghost-hover)',
    active: 'var(--button-ghost-press)',
  },
  borderRadius: 999,
  borderWidth: 0,
  alignItems: 'center',
  gap: { default: 8, sm: 7 },
  transition: 'background-color 140ms ease',
})

const copyText = style({
  fontFamily: 'var(--font-body)',
  color: 'inherit',
  fontSize: { default: 14.5, sm: 13.5 },
  lineHeight: '19px',
  fontWeight: 600,
  letterSpacing: -0.1,
})

const tooltipPopup = style({
  backgroundColor: '#141208',
  color: '#ffffff',
  paddingInline: 10,
  paddingBlock: 5,
  borderRadius: 8,
  fontSize: 12,
  lineHeight: '16px',
  fontWeight: 600,
  boxShadow: '0 6px 20px rgba(0, 0, 0, 0.25)',
})

export default function HomePage() {
  return (
    <HomeDemoProvider>
      <HeadInfo
        title="One is the fastest cross-platform framework."
        description="One turns React DOM and CSS into fully native apps for iOS, macOS, Android, Linux, and the web, with every native API, Bun ahead-of-time compilation, and a tuned C++ core."
      />

      <main className="page-surface home-page">
        <div className="home-hero">
          <div className="home-hero-curve" aria-hidden="true" />
          <div {...heroOuter}>
            <ContainerSm maxWidth={1040}>
              <header>
                <SiteHeader />
              </header>

              <div className="home-hero-layout">
                <div className={`${heroCol.className} home-hero-copy`}>
                  <h1 {...heroH1}>
                    Faster than native,
                    <br />
                    easy as web.
                  </h1>

                  <p {...heroBody}>
                    <strong>
                      One is the all-in-one framework that turns web code into 100% native apps on
                      every platform.
                    </strong>{' '}
                    It gets there with Bun ahead-of-time compilation, an obsessively tuned C++ core,
                    and complete coverage of native APIs. Agents love that it’s just HTML, CSS, and
                    React. Users love that it outruns UIKit and TanStack.
                  </p>

                  <div {...ctaRow}>
                    <Link href="/docs/introduction" className="text-underline-none">
                      <Button size="4" variant="solid">
                        <span {...darkPillText}>Start</span>
                      </Button>
                    </Link>
                    <CopyCommand />
                  </div>
                </div>

                <InteractiveHeroStack />

                <div className="home-benefits" data-highlights-grid="">
                  {BENEFITS.map((item) => (
                    <div key={item.title} className="home-benefit">
                      <h2 className="home-benefit-title">{item.title}</h2>
                      <p className="home-benefit-body">{item.text}</p>
                    </div>
                  ))}
                </div>
              </div>
            </ContainerSm>
          </div>
        </div>

        <ContainerSm maxWidth={1040}>
          <section {...bentoWrap} aria-label="Capabilities">
            <HomeBentoGrid />
          </section>

          <Section
            title="Measured on real hardware across five platforms."
            lead="Canvas frameworks fake native feel, and native wrappers pay a bridge tax. One runs a shared C++ layout and styling core over real OS views and Bun AOT machine code, measured on physical iPad Pro, Android, macOS, Linux, and the web."
          >
            <Grid columns={3} mobileColumns={1}>
              {SPEED_HEADLINES.map((stat) => (
                <Link
                  key={stat.value}
                  href={stat.href}
                  className={`${statCell.className} home-grid-link text-underline-none`}
                >
                  <span {...statValue}>{stat.value}</span>
                  <span {...statLabel}>{stat.label}</span>
                </Link>
              ))}
            </Grid>
            <HomepageBenchmarkHighlights />
          </Section>

          <Section
            title="Write web. Ship real native."
            lead="Keep the HTML and CSS you already know, including Grid, Flex, Tailwind, light-dark(), keyboard insets, and view transitions. Use One.UI for adaptive native controls, or write typed Swift, Objective-C, or Kotlin at any layer."
          >
            <Grid columns={4} mobileColumns={2}>
              {COVERAGE_STATS.map((stat) => (
                <Link
                  key={stat.label}
                  href={stat.href}
                  className={`${statCell.className} home-grid-link text-underline-none`}
                >
                  <span {...proofValue}>{stat.value}</span>
                  <span {...statLabel}>{stat.label}</span>
                </Link>
              ))}
            </Grid>
            <HomeCodeTabs />
          </Section>

          <Section
            title="Shaders, 3D games, and portable apps in the same engine."
            lead="Composite WGSL shaders over native views, run a TypeScript and WebGPU game loop at up to 240 fps with Skia and Three.js, or package a skinnable app into one self-contained Stage bundle."
          >
            <HomeLiveExamplesGrid />
            <div>
              <Link href="/examples" className="one-bento-link">
                All interactive examples
              </Link>
            </div>
          </Section>

          <HomeClose />
        </ContainerSm>
      </main>
    </HomeDemoProvider>
  )
}

const BENEFITS = [
  {
    title: 'Fully native UI and APIs',
    text: 'UIKit, AppKit, Material 3, GTK, and DOM with Liquid Glass and Dynamic Type.',
  },
  {
    title: 'Fastest, everywhere',
    text: 'At the top of benchmarks across web, iOS, and Android.',
  },
  {
    title: 'All-in-one binary',
    text: 'Compiler, bundler, router, type checker, tests, and MCP in one binary.',
  },
  {
    title: 'Platform-native, or not',
    text: 'Flutter or React Native? Why not both. One lets you do either.',
  },
]

const TARGETS = [
  ['apple', 'iOS, macOS', 'swift', 'UIKit, AppKit'],
  ['android', 'Android', 'materialdesign', 'Material 3'],
  ['linux', 'Linux', 'gtk', 'GTK 4'],
  ['globe', 'Web', 'html5', 'DOM, CSS'],
] as const

function HomeBentoGrid() {
  return (
    <div className="one-bento">
      <article className="one-bento-tile one-bento-7">
        <div className="one-bento-copy">
          <h3 className="one-bento-title">Five platforms with one codebase</h3>
          <p className="one-bento-desc">
            Write standard HTML, CSS, and React once. Bun AOT compiles your app to machine code
            while One’s shared C++ layout and CSS engine drives real OS views on every platform.
          </p>
        </div>
        <div className="one-bento-platforms" aria-label="Platforms and the toolkits One drives">
          {TARGETS.map(([mark, name]) => (
            <span key={name}>
              <BrandMark name={mark} />
              {name}
            </span>
          ))}
          {TARGETS.map(([, , mark, toolkit]) => (
            <span key={toolkit} className="one-bento-toolkit">
              <BrandMark name={mark} />
              {toolkit}
            </span>
          ))}
        </div>
        <div className="one-bento-links">
          <Link href="/docs/quick-start" className="one-bento-link">
            Quick start
          </Link>
          <Link href="/docs/guides-desktop-native" className="one-bento-link">
            Desktop and mobile
          </Link>
        </div>
      </article>

      <article className="one-bento-tile one-bento-5">
        <div className="one-bento-copy">
          <h3 className="one-bento-title">Rich features</h3>
          <p className="one-bento-desc">
            <code>'use background'</code> runs an async function on a worker thread.{' '}
            <code>'use dom'</code> renders web content easily. Loaders can return server driven UI.
          </p>
        </div>
        <DirectivesArt />
      </article>

      <article className="one-bento-tile one-bento-4">
        <div className="one-bento-copy">
          <h3 className="one-bento-title">Per-route render modes</h3>
          <p className="one-bento-desc">
            A file suffix picks how each route renders: <code>+ssg</code>, <code>+ssr</code>,{' '}
            <code>+spa</code>, or <code>+api</code>. Deploy to Cloudflare Workers, Vercel, Node, Bun,
            or any static host.
          </p>
        </div>
        <RenderModesArt />
      </article>

      <article className="one-bento-tile one-bento-4">
        <div className="one-bento-copy">
          <h3 className="one-bento-title">Built for coding agents</h3>
          <p className="one-bento-desc">
            The docs ship inside the binary, and <code>one mcp</code>, <code>one check</code>, and{' '}
            <code>one verify</code> answer an agent without it reading One’s source.
          </p>
        </div>
        <AgentsArt />
      </article>

      <article className="one-bento-tile one-bento-4">
        <div className="one-bento-copy">
          <h3 className="one-bento-title">Signed OTA updates</h3>
          <p className="one-bento-desc">
            Push signed JavaScript, CSS, and asset updates to installed apps with automatic crash
            rollback. Native code ships with your store build.
          </p>
        </div>
        <UpdatesArt />
      </article>

      <article className="one-bento-tile one-bento-6">
        <div className="one-bento-copy">
          <h3 className="one-bento-title">Native controls and GPU effects</h3>
          <p className="one-bento-desc">
            45+ One.UI controls that adapt to each platform, plus Widgets and Live Activities. When
            you need more, call Swift, Objective-C, or Kotlin directly, fully typed.
          </p>
        </div>
        <ControlsArt />
        <div className="one-bento-links">
          <Link href="/docs/guides-ios-ui-liquid-glass" className="one-bento-link">
            Liquid Glass
          </Link>
          <Link href="/docs/guides-ios-apis" className="one-bento-link">
            Native APIs
          </Link>
          <Link href="/ui" className="one-bento-link">
            All controls
          </Link>
        </div>
      </article>

      <article className="one-bento-tile one-bento-6">
        <div className="one-bento-copy">
          <h3 className="one-bento-title">Bring your React Native app</h3>
          <p className="one-bento-desc">
            Your React Native app runs on One as it is. Move screens to HTML, CSS, and One.UI one at
            a time.
          </p>
        </div>
        <MigrateArt />
        <div className="one-bento-links">
          <Link href="/docs/upgrade" className="one-bento-link">
            Migration guide
          </Link>
        </div>
      </article>
    </div>
  )
}

const SPEED_HEADLINES = [
  {
    value: '390 ms',
    label: 'Heavy list fresh launch on physical 120 Hz iPad Pro (unbaked), alongside Exact (517 ms), UIKit (563 ms), and RN (1,682 ms)',
    href: '/docs/benchmarks#bench-heavy-list-fresh-launch',
  },
  {
    value: '211%',
    label: 'MotionMark 1.3 vs Safari WKWebView across 14 stages (12 of 14 above parity), plus 203/224 CSS WPT (Chrome: 200/224)',
    href: '/docs/benchmarks#bench-motionmark-14-stage-mean',
  },
  {
    value: '0.70 s',
    label: 'Web production build on Node 24 (TanStack 1.14 s, Exact 2.44 s, Next.js 16.5 2.77 s) and 38.5 m unattended agent builds',
    href: '/docs/benchmarks#bench-web-production-build',
  },
]

const COVERAGE_STATS = [
  {
    value: '100%',
    label: 'Native SDK coverage across 310 typed Apple SDK modules plus Android',
    href: '/ios-reference',
  },
  {
    value: '203 / 224',
    label: 'WPT app CSS cases passed natively, ahead of Chrome (200 / 224)',
    href: '/docs/benchmarks#bench-css-wpt-app-suite',
  },
  {
    value: '62 / 62',
    label: 'HTML DOM APIs matched across native hosts',
    href: '/docs/app-model',
  },
  {
    value: '45+ / 60+',
    label: 'Adaptive One.UI native controls and One.* OS device services',
    href: '/native',
  },
]

const CODE_TABS = [
  {
    id: 'html-css',
    label: 'HTML & CSS',
    caption: 'Renders straight to the browser DOM on web, and drives real native views through One’s C++ layout and CSS core on iOS, macOS, Android, and Linux.',
    code: `import { style } from 'one'

export function StatusRow({ title, state }: Props) {
  return (
    <section {...card}>
      <h2 style={{ font: '-apple-system-headline', margin: 0 }}>
        {title}
      </h2>
      <span
        style={{
          font: '-apple-system-subheadline',
          opacity: 0.7,
        }}
      >
        {state}
      </span>
    </section>
  )
}

const card = style({
  display: 'grid',
  gridTemplateColumns: '1fr auto',
  alignItems: 'center',
  paddingBlock: 14,
  paddingInline: 16,
  borderRadius: 14,
  backgroundColor: 'light-dark(#f5f5f7, #1c1c1e)',
  color: 'light-dark(#1d1d1f, #f5f5f7)',
})`,
  },
  {
    id: 'one-ui',
    label: 'One.UI',
    caption: 'Adaptive native primitives: UIKit sheets, Liquid Glass, Material 3, virtualized 120 fps lists, and system haptics from one API.',
    code: `import { One } from 'one'
import { Dialog, VirtualList } from 'one/ui'

export function Inbox({ rows, open, setOpen }: Props) {
  return (
    <>
      <VirtualList
        items={rows}
        itemKey={(r) => r.id}
        estimatedRowHeight={56}
        renderItem={MessageRow}
      />

      <Dialog.Root
        open={open}
        onOpenChange={setOpen}
        presentation="adaptive"
      >
        <Dialog.Trigger
          onClick={() => One.Haptics.impact('medium')}
        >
          Archive
        </Dialog.Trigger>
        <Dialog.Popup>...</Dialog.Popup>
      </Dialog.Root>
    </>
  )
}`,
  },
  {
    id: 'native-sdks',
    label: 'Native & Workers',
    caption: 'Move heavy work off the UI thread with one directive, call 60+ OS services, or drop into typed Swift, Objective-C, and Kotlin anywhere.',
    code: `import { One } from 'one'
import { Glass } from 'one/ui'

export async function summarizeThread(text: string) {
  'use background'
  return One.LanguageModel.generate({
    prompt: \`Summarize in one line: \${text}\`,
  })
}

export function GlassToolbar({ children }: Props) {
  return (
    <Glass
      variant="regular"
      interactive
      style={{ borderRadius: 20 }}
    >
      {children}
    </Glass>
  )
}`,
  },
] as const

const brandRow = style(row, { alignItems: 'center', gap: 12 })

const SiteHeader = () => (
  <div {...headerRow}>
    <div {...brandRow}>
      <OneWordmark height={27} />
      <AlphaBadge />
    </div>

    <div {...headerRight}>
      <div {...headerButtons}>
        <div {...themeWrap}>
          <ToggleThemeButton />
        </div>

        <a
          href="https://github.com/onejs/one"
          target="_blank"
          rel="noopener noreferrer"
          aria-label="One on GitHub"
          className="home-gh-link"
        >
          <svg
            width={18}
            height={18}
            viewBox="0 0 24 24"
            fill="currentColor"
            aria-hidden="true"
          >
            <path d="M12 .5C5.65.5.5 5.65.5 12c0 5.08 3.29 9.39 7.86 10.91.58.11.79-.25.79-.56 0-.28-.01-1.02-.02-2-3.2.7-3.88-1.54-3.88-1.54-.52-1.33-1.28-1.68-1.28-1.68-1.05-.72.08-.7.08-.7 1.16.08 1.77 1.19 1.77 1.19 1.03 1.77 2.71 1.26 3.37.96.1-.75.4-1.26.73-1.55-2.55-.29-5.24-1.28-5.24-5.69 0-1.26.45-2.29 1.19-3.09-.12-.29-.52-1.46.11-3.05 0 0 .97-.31 3.18 1.18a11.06 11.06 0 0 1 5.79 0c2.21-1.49 3.18-1.18 3.18-1.18.63 1.59.23 2.76.11 3.05.74.8 1.19 1.83 1.19 3.09 0 4.42-2.69 5.4-5.26 5.68.41.36.78 1.07.78 2.15 0 1.55-.01 2.8-.01 3.18 0 .31.21.68.8.56A11.51 11.51 0 0 0 23.5 12C23.5 5.65 18.35.5 12 .5Z" />
          </svg>
        </a>

        <Link href="/examples" className={`${hideSm.className} text-underline-none`}>
          <Button size="4" variant="ghost">
            <span {...navGhostText}>Examples</span>
          </Button>
        </Link>

        <Link href="/docs/introduction" className="text-underline-none">
          <Button size="4" variant="solid">
            <span {...navSolidText}>Docs</span>
          </Button>
        </Link>
      </div>
    </div>
  </div>
)

const HomeClose = () => (
  <section className="home-close" aria-label="Team">
    <p className="home-close-text">
      We built One from years of building cross-platform apps with{' '}
      <a href="https://tamagui.dev">Tamagui</a> and{' '}
      <a href="https://tamagui.dev/takeout">Takeout</a>, and at{' '}
      <a href="https://app.uniswap.org">Uniswap</a>.
    </p>
  </section>
)

const Section = ({
  title,
  lead,
  children,
}: {
  title: string
  lead?: string
  children: React.ReactNode
}) => (
  <section {...sectionCol}>
    <div {...sectionHead}>
      <h2 {...sectionH2}>{title}</h2>
      {lead ? <p {...sectionLead}>{lead}</p> : null}
    </div>
    <div {...sectionBody}>{children}</div>
  </section>
)

// hairline grid: the gap shows the border color between cells
const Grid = ({
  columns,
  mobileColumns,
  bare,
  children,
}: {
  columns: number
  mobileColumns: number
  bare?: boolean
  children: React.ReactNode
}) => (
  <div
    className={bare ? 'home-grid home-grid-bare' : 'home-grid'}
    style={
      {
        '--columns': columns,
        '--mobile-columns': mobileColumns,
      } as React.CSSProperties
    }
  >
    {children}
  </div>
)

// warm dark syntax palette for the home code preview; yellow marks strings only
const CODE_TOKEN =
  /('[^']*'|"[^"]*"|`[^`]*`|\bimport\b|\bfrom\b|\bexport\b|\basync\b|\bfunction\b|\breturn\b|\bconst\b|[{}()<>=/])/
const CODE_COLOR = {
  string: '#e2b53e',
  keyword: 'rgba(244, 240, 230, 0.56)',
  quiet: 'rgba(244, 240, 230, 0.42)',
  text: '#f4f0e6',
}
const KEYWORDS = new Set(['import', 'from', 'export', 'async', 'function', 'return', 'const'])

const HomeCodeTabs = () => {
  const [activeId, setActiveId] = useState<(typeof CODE_TABS)[number]['id']>('html-css')
  const active = CODE_TABS.find((t) => t.id === activeId) ?? CODE_TABS[0]

  return (
    <div className="home-code-shell">
      <div className="home-code-tabs" role="tablist" aria-label="One code examples">
        {CODE_TABS.map((tab) => (
          <button
            key={tab.id}
            type="button"
            role="tab"
            className="home-code-tab"
            aria-selected={tab.id === active.id}
            onClick={() => setActiveId(tab.id)}
          >
            <span className="home-code-tab-label">{tab.label}</span>
            <span className="home-code-tab-caption">{tab.caption}</span>
          </button>
        ))}
      </div>
      <pre {...codePre}>
        <code>
          {active.code.split(CODE_TOKEN).map((part, i) => {
            const color =
              part.startsWith("'") || part.startsWith('"') || part.startsWith('`')
                ? CODE_COLOR.string
                : KEYWORDS.has(part)
                  ? CODE_COLOR.keyword
                  : CODE_TOKEN.test(part)
                    ? CODE_COLOR.quiet
                    : CODE_COLOR.text
            return (
              <span key={i} style={{ color }}>
                {part}
              </span>
            )
          })}
        </code>
      </pre>
    </div>
  )
}

function buildInstallPrompt(origin: string) {
  const npmOption = SITE_CONFIG.npmPublished
    ? `Option B (if you already use Bun): install globally or launch the creator directly:
\`\`\`sh
bun add -g one
# or run without installing globally:
bunx one
\`\`\`
`
    : `Note on npm / bunx: during the One v3 preview, install with the standalone binary above. Do not run \`npm install one\`, \`bun add one\`, or \`bunx one\` yet, because npm's \`one\` package is still v2.
`

  return `Help me install One, set up my coding-agent skills and MCP server, and get a project running.

## 1. Install One globally

Option A (Recommended): standalone \`one\` binary for macOS Apple Silicon and Linux (x64/arm64). Needs no Node, Bun, npm, or sudo:
\`\`\`sh
curl -fsSL ${origin}/install.sh | sh
\`\`\`
Verify the install and keep it up to date anytime:
\`\`\`sh
one --version
one upgrade
\`\`\`

${npmOption}## 2. Load the One agent skill and docs

Fetch the single parent skill first. It covers the architecture, core conventions, and links directly to every topic doc:
- Parent skill: ${origin}/skill.md

Every doc and native reference page is also available as raw Markdown by appending \`.md\` to its URL. Pull only the topics relevant to what we are building:
- App model & One UI controls: ${origin}/docs/app-model.md
- Styling, \`style()\`, values, gestures: ${origin}/docs/styling.md
- Portable CSS rules: ${origin}/docs/css-the-good-parts.md
- Styling reference (all native properties & selectors): ${origin}/docs/styling-reference.md
- Routing, loaders, API routes, deploy: ${origin}/docs/routing.md
- Data, SQLite (\`one/data\`), and sync: ${origin}/docs/data.md
- Native builds & OS services: ${origin}/docs/native.md
- Native API index: ${origin}/native/overview.md
- Testing, verification, and MCP: ${origin}/docs/testing.md

If I want One available as a reusable skill in this workspace or environment, save \`${origin}/skill.md\` into my agent skills folder (for example \`.agents/skills/one/SKILL.md\` or \`.claude/skills/one/SKILL.md\`).

## 3. Create or run a project

Scaffold a full cross-platform app (file routing, strict portable types, \`AGENTS.md\`, and local \`.one/docs/\`):
\`\`\`sh
one create my-app
cd my-app
one dev
\`\`\`
Or start from a single \`index.tsx\` file in an empty directory and run \`one dev\` directly (no \`package.json\` required).

To build native apps (downloads prebuilt native runtimes automatically on first build):
\`\`\`sh
one build --target ios-simulator
one build --target macos
one build --target android
one build --target linux
\`\`\`

## 4. Connect the local MCP server

Add \`.mcp.json\` to the project root so you can query bundled local docs and run \`one check\` and \`one verify\` directly:
\`\`\`json
{
  "mcpServers": {
    "one": {
      "command": "one",
      "args": ["mcp"]
    }
  }
}
\`\`\`

## 5. One coding conventions

- Use semantic HTML (\`main\`, \`section\`, \`button\`, \`input\`), CSS / \`style()\` from \`one\`, \`one/ui\` controls (lists, sheets, menus, dialogs, tabs, popovers, Canvas, ShaderEffect, Camera), and \`One.*\` device services (haptics, notifications, passkeys, secure storage).
- Never import React Native UI primitives (\`View\`, \`Text\`, \`StyleSheet\`) or One v2 / Vite / Metro APIs unless migrating an existing RN screen with \`native.reactNative: true\`.
- When an app should look like a Mac, iPhone, or Android app, use \`one/macos\` (AppKit), \`one/ios\` (SwiftUI), and \`one/android\` (Compose) components in \`*.macos.tsx\`, \`*.ios.tsx\`, and \`*.android.tsx\` files for its chrome and controls.
- Put heavy CPU work in a top-level \`export async function\` whose first statement is \`'use background'\`.

Example component:
\`\`\`tsx
import { One, style } from 'one'

export function SaveBar({ onSave }: { onSave: () => void }) {
  return (
    <section {...bar}>
      <button {...primaryButton} onClick={() => {
        One.Haptics.impact('light')
        onSave()
      }}>
        Save changes
      </button>
    </section>
  )
}

const bar = style({ display: 'flex', gap: 12, alignItems: 'center' })
const primaryButton = style({ padding: '10px 16px', borderRadius: 10 })
\`\`\`

## 6. Verification loop

Before finishing any change, run:
- \`one check\` (portable HTML, JSX, CSS, imports, and TypeScript)
- \`one test\` (cross-target \`*.one.test.ts\` suites)
- \`one verify\` (production build plus light/dark layout, accessibility, overflow, and frame-budget audit)

Start by checking if \`one\` is already installed (\`one --version\`), installing or upgrading it if needed, reading \`${origin}/skill.md\`, and asking what I want to build or set up.`
}

const CopyCommand = () => {
  const [hasCommandCopied, setHasCommandCopied] = useState(false)
  const [tipOpen, setTipOpen] = useState(false)

  useEffect(() => {
    if (!hasCommandCopied) return
    const id = setTimeout(() => setHasCommandCopied(false), 1800)
    return () => clearTimeout(id)
  }, [hasCommandCopied])

  const handleCopyCommand = async () => {
    await copyToClipboard(buildInstallPrompt(resolveSiteOrigin()))
    setHasCommandCopied(true)
  }

  return (
    <Tooltip.Root delay={80} closeDelay={80} onOpenChange={setTipOpen}>
      <Tooltip.Trigger
        {...copyTrigger}
        onClick={handleCopyCommand}
        aria-label="Copy install prompt for your coding agent"
      >
        <span {...copyText}>Agent install</span>

        <span aria-hidden="true" style={{ display: 'inline-flex', opacity: 0.72 }}>
          <svg
            xmlns="http://www.w3.org/2000/svg"
            width={16}
            height={16}
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="2"
          >
            <rect x="9" y="9" width="13" height="13" rx="2" ry="2" />
            <path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1" />
          </svg>
        </span>
      </Tooltip.Trigger>
      <Tooltip.Popup
        side="inline-end"
        sideOffset={8}
        className={`${tooltipPopup.className} one-popup`}
        data-open={tipOpen || hasCommandCopied ? '' : undefined}
      >
        {hasCommandCopied ? 'Copied!' : 'Paste into your agent'}
      </Tooltip.Popup>
    </Tooltip.Root>
  )
}
