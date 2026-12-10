import { Link, style } from 'one'
import { TopNav } from '~/components/TopNav'
import { DocExample, UIOverviewLiveShowcase } from '~/features/docs/DocExamples'
import { InlineAppDemo } from '~/features/examples/DemoPopout'
import { Footer } from '~/features/site/Footer'
import { HeadInfo } from '~/features/site/HeadInfo'
import { col, pageTitle, row } from '~/features/site/styles'

const pageShell = style(col, {
  minHeight: '100vh',
})

const heroWrap = style(col, {
  gap: 12,
  paddingTop: { default: 44, sm: 28 },
  paddingBottom: 28,
})

const introStyle = style({
  fontFamily: 'var(--font-body)',
  fontSize: { default: 18.5, sm: 16.5 },
  lineHeight: { default: '28px', sm: '25px' },
  color: 'var(--color10)',
  maxWidth: 740,
  margin: 0,
})

const cardHeader = style(row, {
  alignItems: 'baseline',
  justifyContent: 'space-between',
  gap: 12,
  flexWrap: 'wrap',
})

const h2Style = style({
  fontFamily: 'var(--font-heading)',
  fontSize: { default: 23, sm: 20 },
  lineHeight: { default: '28px', sm: '26px' },
  letterSpacing: -0.45,
  fontWeight: 700,
  color: 'var(--color12)',
  margin: 0,
})

const descStyle = style({
  fontSize: 14.5,
  lineHeight: '22px',
  color: 'var(--color10)',
  margin: 0,
})

const docLink = style({
  fontSize: 13.5,
  fontWeight: 500,
  color: 'var(--color11)',
  whiteSpace: 'nowrap',
})

export default function ExamplesPage() {
  return (
    <div {...pageShell}>
      <HeadInfo
        title="Examples | One"
        description="Interactive One apps, 3D WebGPU games, skinnable music players, streaming Markdown, WGSL shaders, and live One.UI controls."
      />
      <TopNav />

      <main style={{ flex: 1 }}>
        <div className="examples-container">
          <div {...heroWrap}>
            <h1 {...pageTitle}>Live examples</h1>
            <p {...introStyle}>
              Real apps and controls built with One. Launch OneAmp or Tidekeep side-by-side right
              in your browser, stream interactive Markdown blocks, tweak live WGSL shaders, or test
              native-mapped One.UI primitives.
            </p>
          </div>

          <div className="examples-grid">
            <section className="examples-span-6 examples-card-shell">
              <div {...cardHeader}>
                <h2 {...h2Style}>OneAmp</h2>
                <Link href="/docs/stage-and-skins" {...docLink}>
                  Stage &amp; skins docs →
                </Link>
              </div>
              <p {...descStyle}>
                Skinnable music player with live stereo audio, 10-band EQ, playlist, CRT scanlines,
                and drag-and-drop .wsz skins across web, macOS, iOS, Linux, and Android.
              </p>
              <InlineAppDemo demo="oneamp" height={480} compact priority />
            </section>

            <section className="examples-span-6 examples-card-shell">
              <div {...cardHeader}>
                <h2 {...h2Style}>Tidekeep 3D</h2>
                <div style={{ display: 'flex', flexWrap: 'wrap', gap: 12 }}>
                  <Link href="/docs/game" {...docLink}>
                    3D &amp; games docs →
                  </Link>
                  <a
                    href="https://github.com/onejs/one/tree/main/site/examples/tidekeep"
                    {...docLink}
                  >
                    View source →
                  </a>
                </div>
              </div>
              <p {...descStyle}>
                Playable 3D WebGPU tower-defense game built on one/game with World ECS, dynamic
                lighting, procedural water shaders, and glass HTML HUD overlays.
              </p>
              <InlineAppDemo demo="tidekeep" height={480} compact />
            </section>

            <section className="examples-span-6 examples-card-shell">
              <div {...cardHeader}>
                <h2 {...h2Style}>Field Notes</h2>
                <Link href="/docs/markdown" {...docLink}>
                  Markdown with components →
                </Link>
              </div>
              <p {...descStyle}>
                Incremental Markdown streaming with live embedded React component cards and tables
                for AI chat and itinerary apps.
              </p>
              <DocExample name="field-notes" />
            </section>

            <section className="examples-span-6 examples-card-shell">
              <div {...cardHeader}>
                <h2 {...h2Style}>WGSL Shaders &amp; 2D Canvas</h2>
                <Link href="/docs/graphics" {...docLink}>
                  Graphics docs →
                </Link>
              </div>
              <p {...descStyle}>
                Live GPU fragment shaders composited alongside Skia and Canvas2D drawing driven by
                reactive slider uniforms.
              </p>
              <DocExample name="shader-canvas" />
            </section>

            <section className="examples-span-12 examples-card-shell" style={{ paddingTop: 12 }}>
              <div {...cardHeader}>
                <h2 {...h2Style}>One.UI controls</h2>
                <Link href="/ui" {...docLink}>
                  All UI docs →
                </Link>
              </div>
              <p {...descStyle}>
                Cross-platform inputs, adaptive dialogs and sheets, 10,000-row virtualized lists,
                and syntax-highlighted Code and Diff viewers.
              </p>
              <UIOverviewLiveShowcase />
            </section>
          </div>
        </div>
      </main>

      <div className="examples-container">
        <Footer />
      </div>
    </div>
  )
}
