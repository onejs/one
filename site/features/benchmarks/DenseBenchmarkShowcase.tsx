'use client'

import { Link, style } from 'one'
import { col } from '~/features/site/styles'

type BarRow = {
  name: string
  value: number
  label: string
  lead?: boolean
  failed?: boolean
}

type ChartSpec = {
  title: string
  higherWins?: boolean
  rows: BarRow[]
}

export function benchmarkAnchorId(title: string) {
  return (
    'bench-' +
    title
      .toLowerCase()
      .replace(/[^a-z0-9]+/g, '-')
      .replace(/^-|-$/g, '')
  )
}

const IOS_CHARTS: ChartSpec[] = [
  // Row 1: Heavy list (10k messages), physical 11-inch iPad Pro 120 Hz, unbaked Dec 6
  {
    title: 'Heavy list fresh launch',
    rows: [
      { name: 'One', value: 390.1, label: '390 ms', lead: true },
      { name: 'Exact', value: 516.5, label: '517 ms' },
      { name: 'UIKit', value: 563.2, label: '563 ms' },
      { name: 'RN', value: 1682.4, label: '1,682 ms' },
    ],
  },
  {
    title: 'Heavy list relaunch',
    rows: [
      { name: 'One', value: 360.5, label: '361 ms', lead: true },
      { name: 'Exact', value: 513.6, label: '514 ms' },
      { name: 'UIKit', value: 645.4, label: '645 ms' },
      { name: 'RN', value: 1437.2, label: '1,437 ms' },
    ],
  },
  {
    title: 'Heavy list fresh memory',
    rows: [
      { name: 'One', value: 44.21, label: '44.2 MB', lead: true },
      { name: 'Exact', value: 44.42, label: '44.4 MB' },
      { name: 'UIKit', value: 51.03, label: '51.0 MB' },
      { name: 'RN', value: 148.69, label: '148.7 MB' },
    ],
  },

  // Row 2: Crypto 5k (4 arms) + 10k chat scroll (3 arms), physical iPad Pro 120 Hz
  {
    title: 'Crypto 5k fresh launch',
    rows: [
      { name: 'One', value: 214.5, label: '215 ms', lead: true },
      { name: 'UIKit', value: 243.1, label: '243 ms' },
      { name: 'Exact', value: 482.3, label: '482 ms' },
      { name: 'RN', value: 985.2, label: '985 ms' },
    ],
  },
  {
    title: 'Crypto 5k relaunch',
    rows: [
      { name: 'One', value: 149.7, label: '150 ms', lead: true },
      { name: 'UIKit', value: 214.9, label: '215 ms' },
      { name: 'Exact', value: 508.1, label: '508 ms' },
      { name: 'RN', value: 651.1, label: '651 ms' },
    ],
  },
  {
    title: '10k chat scroll p95',
    rows: [
      { name: 'One', value: 29.85, label: '29.9 ms', lead: true },
      { name: 'RN', value: 62.4, label: '62.4 ms' },
      { name: 'Exact', value: 130.3, label: '130.3 ms' },
    ],
  },

  // Row 3: 120 Hz heavy-list fling (physical iPad Pro, Dec 4 unbaked)
  {
    title: '120 Hz fling FPS',
    higherWins: true,
    rows: [
      { name: 'One', value: 119.95, label: '120.0 fps', lead: true },
      { name: 'Exact', value: 114.5, label: '114.5 fps' },
    ],
  },
  {
    title: '120 Hz fling callback p95',
    rows: [
      { name: 'One', value: 8.46, label: '8.5 ms', lead: true },
      { name: 'Exact', value: 13.16, label: '13.2 ms' },
    ],
  },
  {
    title: '120 Hz fling scroll CPU',
    rows: [
      { name: 'One', value: 82.7, label: '82.7%', lead: true },
      { name: 'Exact', value: 137.8, label: '137.8%' },
    ],
  },

  // Row 4: ShopBench Everbloom storefront (4 frameworks, Dec 6)
  {
    title: 'ShopBench peak memory',
    rows: [
      { name: 'Exact', value: 57.15, label: '57.2 MB' },
      { name: 'One', value: 74.42, label: '74.4 MB', lead: true },
      { name: 'NSH', value: 295.52, label: '295.5 MB' },
      { name: 'NitroUI', value: 453.33, label: '453.3 MB' },
    ],
  },
  {
    title: 'ShopBench journey CPU',
    rows: [
      { name: 'NSH', value: 46.09, label: '46.1 s' },
      { name: 'One', value: 46.34, label: '46.3 s', lead: true },
      { name: 'Exact', value: 48.14, label: '48.1 s' },
      { name: 'NitroUI', value: 55.32, label: '55.3 s' },
    ],
  },
  {
    title: 'ShopBench iPad launch (L2)',
    rows: [
      { name: 'NSH', value: 176.5, label: '177 ms' },
      { name: 'One', value: 335.9, label: '336 ms', lead: true },
      { name: 'NitroUI', value: 513.2, label: '513 ms' },
      { name: 'Exact', value: 666.4, label: '666 ms' },
    ],
  },
]

const DESKTOP_AND_ANDROID_CHARTS: ChartSpec[] = [
  // Row 1: macOS native desktop (Markdown & 500-row Quote Table)
  {
    title: 'macOS Markdown (2.4 MB)',
    rows: [
      { name: 'One', value: 252.4, label: '252 ms', lead: true },
      { name: 'Exact', value: 441.8, label: '442 ms' },
      { name: 'AppKit', value: 1301.9, label: '1,302 ms' },
    ],
  },
  {
    title: 'Mac quotes 200/s CPU',
    rows: [
      { name: 'One', value: 31.62, label: '31.6%', lead: true },
      { name: 'NSH', value: 85.96, label: '86.0%' },
    ],
  },
  {
    title: 'Mac quotes 1,000/s CPU',
    rows: [
      { name: 'One', value: 32.15, label: '32.2%', lead: true },
      { name: 'NSH', value: 84.82, label: '84.8%' },
    ],
  },

  // Row 2: Physical Android xplat-benchmarks Size L (#1 wins)
  {
    title: 'Android grid dashboard (L)',
    rows: [
      { name: 'One', value: 213.7, label: '214 ms', lead: true },
      { name: 'Views', value: 334.2, label: '334 ms' },
      { name: 'Compose', value: 486.0, label: '486 ms' },
      { name: 'NSH', value: 901.2, label: '901 ms' },
      { name: 'RN', value: 2125.0, label: '2,125 ms' },
    ],
  },
  {
    title: 'Android style relayout (L)',
    rows: [
      { name: 'One', value: 110.8, label: '111 ms', lead: true },
      { name: 'Compose', value: 130.8, label: '131 ms' },
      { name: 'Views', value: 256.9, label: '257 ms' },
      { name: 'NSH', value: 271.1, label: '271 ms' },
      { name: 'Lynx', value: 324.5, label: '325 ms' },
    ],
  },
  {
    title: 'Android insert-remove (L)',
    rows: [
      { name: 'One', value: 699.5, label: '700 ms', lead: true },
      { name: 'Compose', value: 1224.0, label: '1,224 ms' },
      { name: 'Views', value: 2037.5, label: '2,038 ms' },
      { name: 'NSH', value: 2253.0, label: '2,253 ms' },
      { name: 'Lynx', value: 2772.0, label: '2,772 ms' },
    ],
  },

  // Row 3: Physical Android relayout mount, 5k scroll + Linux quotes idle
  {
    title: 'Android relayout mount (L)',
    rows: [
      { name: 'One', value: 195.1, label: '195 ms', lead: true },
      { name: 'Compose', value: 222.0, label: '222 ms' },
      { name: 'Views', value: 445.4, label: '445 ms' },
      { name: 'NSH', value: 535.3, label: '535 ms' },
      { name: 'Lynx', value: 759.0, label: '759 ms' },
    ],
  },
  {
    title: 'Android 5k scroll HWUI p95',
    rows: [
      { name: 'Views', value: 14.0, label: '14.0 ms' },
      { name: 'NSH', value: 15.5, label: '15.5 ms' },
      { name: 'RN', value: 23.0, label: '23.0 ms' },
      { name: 'One', value: 31.5, label: '31.5 ms', lead: true },
      { name: 'Compose', value: 42.0, label: '42.0 ms' },
    ],
  },
  {
    title: 'Linux quotes idle CPU',
    rows: [
      { name: 'One', value: 0.57, label: '0.57%', lead: true },
      { name: 'NSH', value: 4.92, label: '4.92%' },
    ],
  },
]

const WEB_AND_BROWSER_CHARTS: ChartSpec[] = [
  // Row 1: SignalDesk 4-framework Web suite (quiet air-16, Dec 6)
  {
    title: 'Web production build',
    rows: [
      { name: 'One', value: 0.695, label: '0.70 s', lead: true },
      { name: 'TanStack', value: 1.138, label: '1.14 s' },
      { name: 'Exact', value: 2.439, label: '2.44 s' },
      { name: 'Next.js', value: 2.768, label: '2.77 s' },
    ],
  },
  {
    title: 'Web SSR first byte (TTFB)',
    rows: [
      { name: 'One', value: 1.0, label: '1.00 ms', lead: true },
      { name: 'TanStack', value: 1.3, label: '1.30 ms' },
      { name: 'Next.js', value: 2.5, label: '2.50 ms' },
    ],
  },
  {
    title: 'Web warm edit to screen',
    rows: [
      { name: 'Next.js', value: 48.4, label: '48.4 ms' },
      { name: 'One', value: 48.8, label: '48.8 ms', lead: true },
      { name: 'TanStack', value: 98.8, label: '98.8 ms' },
      { name: 'Exact', value: 2445.6, label: 'reload', failed: true },
    ],
  },

  // Row 2: SignalDesk wire size & RAM + One Docs 12/12 build
  {
    title: 'Web initial JS (gzip)',
    rows: [
      { name: 'One', value: 88.56, label: '88.6 KB', lead: true },
      { name: 'TanStack', value: 91.21, label: '91.2 KB' },
      { name: 'Next.js', value: 147.27, label: '147.3 KB' },
    ],
  },
  {
    title: 'Web server memory',
    rows: [
      { name: 'TanStack', value: 77.22, label: '77 MiB' },
      { name: 'Exact', value: 78.25, label: '78 MiB' },
      { name: 'One', value: 83.55, label: '84 MiB', lead: true },
      { name: 'Next.js', value: 147.27, label: '147 MiB' },
    ],
  },
  {
    title: 'Docs production build',
    rows: [
      { name: 'One', value: 28.15, label: '28.2 s', lead: true },
      { name: 'TanStack', value: 45.67, label: '45.7 s' },
    ],
  },

  // Row 3: One Docs 12/12 sweep vs TanStack Start (Dec 4)
  {
    title: 'Docs edit to screen',
    rows: [
      { name: 'One', value: 283, label: '283 ms', lead: true },
      { name: 'TanStack', value: 1441, label: '1,441 ms' },
    ],
  },
  {
    title: 'Docs JS per route',
    rows: [
      { name: 'One', value: 230.8, label: '231 KB', lead: true },
      { name: 'TanStack', value: 272.0, label: '272 KB' },
    ],
  },
  {
    title: 'Docs server memory',
    rows: [
      { name: 'One', value: 85.0, label: '85 MiB', lead: true },
      { name: 'TanStack', value: 244.4, label: '244 MiB' },
    ],
  },

  // Row 4: Team Machine populated Chats + Hot reload
  {
    title: 'Chats edit to screen',
    rows: [
      { name: 'One', value: 60.2, label: '60 ms', lead: true },
      { name: 'TanStack', value: 342.9, label: '343 ms' },
    ],
  },
  {
    title: 'Hot reload (web starter)',
    rows: [
      { name: 'One', value: 21.9, label: '21.9 ms', lead: true },
      { name: 'Exact ref', value: 99, label: '99 ms' },
    ],
  },
  {
    title: 'Hot reload (iOS sim Chats)',
    rows: [
      { name: 'One', value: 57.8, label: '57.8 ms', lead: true },
      { name: 'Exact ref', value: 99, label: '99 ms' },
    ],
  },

  // Row 5: Native CSS engine parity (WPT CSS + MotionMark 1.3 vs Safari)
  {
    title: 'CSS WPT app suite',
    higherWins: true,
    rows: [
      { name: 'One', value: 90.6, label: '90.6%', lead: true },
      { name: 'Chrome', value: 89.3, label: '89.3%' },
    ],
  },
  {
    title: 'MotionMark SVG masks',
    higherWins: true,
    rows: [
      { name: 'One', value: 2706, label: '2,706%', lead: true },
      { name: 'Safari', value: 100, label: '100%' },
    ],
  },
  {
    title: 'MotionMark 14-stage mean',
    higherWins: true,
    rows: [
      { name: 'One', value: 211.2, label: '211.2%', lead: true },
      { name: 'Safari', value: 100, label: '100%' },
    ],
  },
]

const CODING_AGENT_CHARTS: ChartSpec[] = [
  // Row 1: Cross-platform Fieldbook (Web + iOS, one codebase, 70-turn cap)
  {
    title: 'Fieldbook time (Web + iOS)',
    rows: [
      { name: 'One', value: 38.5, label: '38.5 m', lead: true },
      { name: 'Exact', value: 101.4, label: '101.4 m' },
      { name: 'NSH', value: 15.8, label: '1/6 web', failed: true },
    ],
  },
  {
    title: 'Fieldbook tokens (Web + iOS)',
    rows: [
      { name: 'One', value: 5.48, label: '5.48M', lead: true },
      { name: 'Exact', value: 6.43, label: '6.43M' },
      { name: 'NSH', value: 1.98, label: '1/6 web', failed: true },
    ],
  },
  {
    title: 'Fieldbook cost (Web + iOS)',
    rows: [
      { name: 'One', value: 2.63, label: '$2.63', lead: true },
      { name: 'Exact', value: 3.12, label: '$3.12' },
      { name: 'NSH', value: 2.81, label: '1/6 web', failed: true },
    ],
  },

  // Row 2: Web Pokédex (54-test Playwright suite, Nov 22)
  {
    title: 'Pokédex agent build time',
    rows: [
      { name: 'One', value: 79.8, label: '79.8 m', lead: true },
      { name: 'Exact', value: 160.9, label: '160.9 m' },
      { name: 'TanStack', value: 32.8, label: 'failed', failed: true },
    ],
  },
  {
    title: 'Pokédex tokens (54 tests)',
    rows: [
      { name: 'One', value: 5.53, label: '5.53M', lead: true },
      { name: 'Exact', value: 8.12, label: '8.12M' },
      { name: 'TanStack', value: 8.0, label: 'failed', failed: true },
    ],
  },
  {
    title: 'Pokédex cost (54 tests)',
    rows: [
      { name: 'One', value: 10.53, label: '$10.53', lead: true },
      { name: 'Exact', value: 14.67, label: '$14.67' },
      { name: 'TanStack', value: 4.73, label: 'failed', failed: true },
    ],
  },
]

const TOTAL_BENCHMARKS =
  IOS_CHARTS.length +
  DESKTOP_AND_ANDROID_CHARTS.length +
  WEB_AND_BROWSER_CHARTS.length +
  CODING_AGENT_CHARTS.length

const showcaseWrap = style(col, {
  gap: 32,
})

const gridBlock = style(col, {
  gap: 12,
})

const gridHeading = style({
  fontFamily: 'var(--font-heading)',
  fontSize: { default: 20, sm: 18 },
  lineHeight: { default: '25px', sm: '23px' },
  letterSpacing: -0.35,
  fontWeight: 600,
  color: 'var(--color12)',
  margin: 0,
})

const cellBox = style(col, {
  padding: { default: 18, sm: 16 },
  gap: 10,
})

const cellHead = style({
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'baseline',
  justifyContent: 'space-between',
  gap: 8,
})

const cellTitle = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 14,
  lineHeight: '19px',
  letterSpacing: -0.2,
  fontWeight: 600,
  color: 'var(--color12)',
})

const higherNote = style({
  fontSize: 11.5,
  lineHeight: '16px',
  color: 'var(--color10)',
  whiteSpace: 'nowrap',
})

const footnoteWrap = style(col, {
  gap: 8,
})

const footnoteText = style({
  fontSize: 12.5,
  lineHeight: '19px',
  color: 'var(--color10)',
  margin: 0,
})

const footerLink = style({
  fontFamily: 'var(--font-body)',
  fontSize: 15.5,
  lineHeight: '22px',
  fontWeight: 500,
  color: 'var(--link-color)',
  textDecoration: 'none',
})

function ChartCell({ chart, href }: { chart: ChartSpec; href?: string }) {
  const max = Math.max(...chart.rows.map((r) => r.value))
  const content = (
    <>
      <div {...cellHead}>
        <span {...cellTitle}>{chart.title}</span>
        {chart.higherWins ? <span {...higherNote}>higher wins</span> : null}
      </div>
      <div className="clean-bars">
        {chart.rows.map((r) => {
          const pct = Math.max((r.value / max) * 100, 3)
          return (
            <div key={r.name} className="clean-bar-row">
              <span className={r.lead ? 'clean-bar-name clean-bar-name-lead' : 'clean-bar-name'}>
                {r.name}
              </span>
              <div className="clean-bar-track">
                <div
                  className={
                    r.lead
                      ? 'clean-bar-fill clean-bar-fill-lead'
                      : r.failed
                        ? 'clean-bar-fill clean-bar-fill-fail'
                        : 'clean-bar-fill'
                  }
                  style={{ width: `${pct}%` }}
                />
              </div>
              <span
                className={
                  r.lead
                    ? 'clean-bar-val clean-bar-val-lead'
                    : r.failed
                      ? 'clean-bar-val clean-bar-val-fail'
                      : 'clean-bar-val'
                }
              >
                {r.label}
              </span>
            </div>
          )
        })}
      </div>
    </>
  )
  if (href) {
    return (
      <Link href={href} className={`${cellBox.className} home-grid-link text-underline-none`}>
        {content}
      </Link>
    )
  }
  return (
    <div id={benchmarkAnchorId(chart.title)} {...cellBox} style={{ scrollMarginTop: 84 }}>
      {content}
    </div>
  )
}

export function DenseBenchmarkShowcase({
  showFooterLink = true,
}: {
  showFooterLink?: boolean
} = {}) {
  return (
    <div {...showcaseWrap} data-bench-showcase="">
      <div {...gridBlock} data-bench-group="ios">
        <h3 {...gridHeading}>Native iOS (physical iPad Pro 120 Hz and ShopBench)</h3>
        <div
          className="home-grid clean-bench-grid"
          style={{ '--columns': 3, '--mobile-columns': 1 } as React.CSSProperties}
        >
          {IOS_CHARTS.map((chart) => (
            <ChartCell key={chart.title} chart={chart} />
          ))}
        </div>
      </div>

      <div {...gridBlock} data-bench-group="desktop-android">
        <h3 {...gridHeading}>Desktop (macOS and Linux) and native Android</h3>
        <div
          className="home-grid clean-bench-grid"
          style={{ '--columns': 3, '--mobile-columns': 1 } as React.CSSProperties}
        >
          {DESKTOP_AND_ANDROID_CHARTS.map((chart) => (
            <ChartCell key={chart.title} chart={chart} />
          ))}
        </div>
      </div>

      <div {...gridBlock} data-bench-group="web">
        <h3 {...gridHeading}>Web and browser parity</h3>
        <div
          className="home-grid clean-bench-grid"
          style={{ '--columns': 3, '--mobile-columns': 1 } as React.CSSProperties}
        >
          {WEB_AND_BROWSER_CHARTS.map((chart) => (
            <ChartCell key={chart.title} chart={chart} />
          ))}
        </div>
      </div>

      <div {...gridBlock} data-bench-group="agents">
        <h3 {...gridHeading}>Coding agents</h3>
        <div
          className="home-grid clean-bench-grid"
          style={{ '--columns': 3, '--mobile-columns': 1 } as React.CSSProperties}
        >
          {CODING_AGENT_CHARTS.map((chart) => (
            <ChartCell key={chart.title} chart={chart} />
          ))}
        </div>
      </div>

      <div {...footnoteWrap}>
        <p {...footnoteText}>
          iOS rows are unbaked signed Release builds on a physical 11-inch iPad Pro (iPadOS 26.7.3, 120 Hz, Dec 4–6, 2026) with full-resolution Frame 1 verification across both run orders. ShopBench runs the unmodified Everbloom storefront across One v3, Exact, Native Shell 0.4, and NitroUI 0.3 with zero replay misses. Desktop rows cover macOS Markdown launch (60 Hz ScreenCaptureKit), Mac 500-row Quote Table (Dec 4), and Linux GTK 4 headless Weston (Dec 6). Android rows ran on a physical Moto G Stylus 2022 (Android 12, 90 Hz, Dec 6) across xplat-benchmarks Size L (RN omitted from relayout and insert-remove bars where it exceeded 3 s and 28 s; full figures in the tables below). Web rows cover the equal-work 3-route SignalDesk suite against TanStack Start 1.169.7, Exact, and Next.js 16.5 Turbopack on Node 24 + Chromium 156, plus the One Docs 12/12 sweep and Team Machine Chats. Browser parity grades 224 WPT app CSS cases (203/224 native vs 200/224 Chromium) and all 14 MotionMark 1.3 stages vs Safari WKWebView. Coding agents ran unattended Claude Sonnet 4.6 on Nov 22.
        </p>
        {showFooterLink ? (
          <div>
            <Link href="/docs/benchmarks" {...footerLink}>
              Methodology and every number →
            </Link>
          </div>
        ) : null}
      </div>
    </div>
  )
}

const HOMEPAGE_BENCH_GROUPS: Array<{ title: string; charts: ChartSpec[] }> = [
  {
    title: 'Native iOS (physical iPad Pro 120 Hz)',
    charts: [
      IOS_CHARTS[0]!, // Heavy list fresh launch (4 arms: One, Exact, UIKit, RN)
      IOS_CHARTS[3]!, // Crypto 5k fresh launch (4 arms: One, UIKit, Exact, RN)
      IOS_CHARTS[5]!, // 10k chat scroll p95 (3 arms: One, RN, Exact)
    ],
  },
  {
    title: 'Web and native CSS engine',
    charts: [
      WEB_AND_BROWSER_CHARTS[0]!, // Web production build (4 arms: One, TanStack, Exact, Next.js)
      WEB_AND_BROWSER_CHARTS[14]!, // MotionMark 14-stage mean (One vs Safari WK)
      WEB_AND_BROWSER_CHARTS[12]!, // CSS WPT app suite (One vs Chrome)
    ],
  },
  {
    title: 'Android, ShopBench, and coding agents',
    charts: [
      DESKTOP_AND_ANDROID_CHARTS[3]!, // Android grid dashboard L (5 arms)
      IOS_CHARTS[9]!, // ShopBench peak memory (4 arms: Exact, One, NSH, NitroUI)
      CODING_AGENT_CHARTS[0]!, // Fieldbook time Web + iOS (3 arms: One, Exact, NSH)
    ],
  },
]

const highlightGroupHeading = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 15.5,
  lineHeight: '21px',
  letterSpacing: -0.2,
  fontWeight: 600,
  color: 'var(--color11)',
  margin: 0,
})

const highlightGroupsWrap = style(col, {
  gap: 24,
})

export function HomepageBenchmarkHighlights() {
  return (
    <div {...highlightGroupsWrap} data-bench-highlights="">
      {HOMEPAGE_BENCH_GROUPS.map((group) => (
        <div key={group.title} {...gridBlock}>
          <h3 {...highlightGroupHeading}>{group.title}</h3>
          <div
            className="home-grid clean-bench-grid"
            style={{ '--columns': 3, '--mobile-columns': 1 } as React.CSSProperties}
          >
            {group.charts.map((chart) => (
              <ChartCell
                key={chart.title}
                chart={chart}
                href={`/docs/benchmarks#${benchmarkAnchorId(chart.title)}`}
              />
            ))}
          </div>
        </div>
      ))}

      <div {...footnoteWrap}>
        <p {...footnoteText}>
          Matched release runs on physical hardware and quiet hosts: unbaked 11-inch iPad Pro 120 Hz builds, macOS arm64, physical Moto G Stylus 2022 (90 Hz), Node 24 + Chromium 156 web runs, and unattended Claude Sonnet 4.6 agent runs.
        </p>
        <div>
          <Link href="/docs/benchmarks" {...footerLink}>
            All {TOTAL_BENCHMARKS} benchmarks and methodology →
          </Link>
        </div>
      </div>
    </div>
  )
}
