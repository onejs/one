'use client'

import { Link, style } from 'one'
import { createContext, useContext, useState, type ReactNode } from 'react'
import { col, row } from '~/features/site/styles'
import { type DemoId, FloatingOneAmpWindow, TidekeepModal } from './DemoPopout'

type DemoLauncherContextValue = {
  oneampOpen: boolean
  tidekeepOpen: boolean
  openDemo: (id: DemoId) => void
  closeDemo: (id: DemoId) => void
}

const DemoLauncherContext = createContext<DemoLauncherContextValue>({
  oneampOpen: false,
  tidekeepOpen: false,
  openDemo: () => {},
  closeDemo: () => {},
})

export function HomeDemoProvider({ children }: { children: ReactNode }) {
  const [oneampOpen, setOneampOpen] = useState(false)
  const [tidekeepOpen, setTidekeepOpen] = useState(false)

  const openDemo = (id: DemoId) => {
    if (id === 'oneamp') setOneampOpen(true)
    if (id === 'tidekeep') setTidekeepOpen(true)
  }

  const closeDemo = (id: DemoId) => {
    if (id === 'oneamp') setOneampOpen(false)
    if (id === 'tidekeep') setTidekeepOpen(false)
  }

  return (
    <DemoLauncherContext.Provider value={{ oneampOpen, tidekeepOpen, openDemo, closeDemo }}>
      {children}
      {oneampOpen ? <FloatingOneAmpWindow onClose={() => setOneampOpen(false)} /> : null}
      {tidekeepOpen ? <TidekeepModal onClose={() => setTidekeepOpen(false)} /> : null}
    </DemoLauncherContext.Provider>
  )
}

function PlayGlyph() {
  return (
    <svg width={11} height={11} viewBox="0 0 16 16" fill="currentColor" aria-hidden="true">
      <path d="M4.2 2.6a.9.9 0 0 1 1.35-.77l8.2 5.15a.9.9 0 0 1 0 1.54l-8.2 5.15a.9.9 0 0 1-1.35-.77V2.6Z" />
    </svg>
  )
}

export function InteractiveHeroStack() {
  const { openDemo } = useContext(DemoLauncherContext)

  return (
    <div className="hero-stack hero-stack-interactive">
      <img
        className="hero-shot hero-mac"
        src="/hero/mac.webp"
        srcSet="/hero/mac-sm.webp 640w, /hero/mac.webp 1100w"
        sizes="(max-width: 800px) 76vw, 470px"
        width={1100}
        height={760}
        fetchPriority="high"
        decoding="sync"
        alt="Team Machine on macOS"
      />
      <img
        className="hero-shot hero-duo"
        src="/hero/duo.webp"
        srcSet="/hero/duo-sm.webp 460w, /hero/duo.webp 820w"
        sizes="(max-width: 800px) 62vw, 410px"
        width={820}
        height={578}
        fetchPriority="high"
        decoding="sync"
        alt="Team Machine on a folding phone"
      />
      <img
        className="hero-shot hero-iphone"
        src="/hero/iphone.webp"
        srcSet="/hero/iphone-sm.webp 210w, /hero/iphone.webp 420w"
        sizes="(max-width: 800px) 24vw, 160px"
        width={420}
        height={913}
        fetchPriority="high"
        decoding="sync"
        alt="Team Machine on iPhone"
      />

      <button
        type="button"
        className="hero-shot hero-tidekeep hero-launch-card"
        onClick={() => openDemo('tidekeep')}
        aria-label="Play Tidekeep 3D game live"
      >
        <img
          src="/hero/tidekeep.webp"
          srcSet="/hero/tidekeep-sm.webp 260w, /hero/tidekeep.webp 680w"
          sizes="(max-width: 800px) 33vw, 220px"
          alt="Tidekeep 3D tower-defense game"
          width={680}
          height={425}
          decoding="sync"
          style={{ width: '100%', height: '100%', objectFit: 'cover', display: 'block' }}
        />
        <span className="hero-launch-badge hero-launch-badge-icon">
          <PlayGlyph />
        </span>
      </button>

      <button
        type="button"
        className="hero-shot hero-xmms hero-launch-card"
        onClick={() => openDemo('oneamp')}
        aria-label="Pop out OneAmp live music player"
      >
        <img
          src="/hero/oneamp-xmms.webp"
          srcSet="/hero/oneamp-xmms-sm.webp 300w, /hero/oneamp-xmms.webp 550w"
          sizes="(max-width: 800px) 36vw, 264px"
          width={550}
          height={232}
          decoding="sync"
          alt="OneAmp music player with classic skin"
          style={{ width: '100%', height: 'auto', display: 'block', imageRendering: 'pixelated' }}
        />
      </button>

      <button
        type="button"
        className="hero-shot hero-topaz hero-launch-card"
        onClick={() => openDemo('oneamp')}
        aria-label="Pop out OneAmp live music player with Cobalt skin"
      >
        <img
          src="/hero/oneamp-topaz.webp"
          srcSet="/hero/oneamp-topaz-sm.webp 300w, /hero/oneamp-topaz.webp 550w"
          sizes="(max-width: 800px) 36vw, 264px"
          width={550}
          height={232}
          decoding="sync"
          alt="OneAmp music player with Cobalt skin"
          style={{ width: '100%', height: 'auto', display: 'block', imageRendering: 'pixelated' }}
        />
        <span className="hero-launch-badge">
          <PlayGlyph />
          <span>Pop out OneAmp</span>
        </span>
      </button>
    </div>
  )
}

const launcherRow = style(row, {
  alignItems: 'center',
  gap: { default: 8, sm: 6 },
  flexWrap: { default: 'wrap', sm: 'nowrap' },
  marginTop: { default: 6, sm: 2 },
})

const launcherLabel = style({
  fontSize: 13.5,
  lineHeight: '20px',
  fontWeight: 500,
  color: 'rgba(20, 18, 8, 0.7)',
  marginRight: 2,
  display: { default: 'inline', sm: 'none' },
})

const launcherChip = style(row, {
  alignItems: 'center',
  gap: 6,
  height: { default: 32, sm: 30 },
  paddingInline: { default: 12, sm: 11 },
  borderRadius: 999,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'rgba(20, 18, 8, 0.16)',
  backgroundColor: {
    default: 'rgba(255, 255, 255, 0.56)',
    hover: 'rgba(255, 255, 255, 0.88)',
  },
  color: '#141208',
  fontSize: { default: 13, sm: 12.5 },
  fontWeight: 600,
  cursor: 'pointer',
  whiteSpace: 'nowrap',
  transition: 'background-color 140ms ease, transform 140ms ease',
})

const allExamplesLink = style({
  fontSize: { default: 13.5, sm: 12.5 },
  lineHeight: '20px',
  fontWeight: 500,
  color: 'rgba(20, 18, 8, 0.82)',
  marginLeft: { default: 4, sm: 2 },
  whiteSpace: 'nowrap',
})

export function HeroLiveLaunchers() {
  return (
    <div {...launcherRow} className={`${launcherRow.className} hero-live-launchers`}>
      <Link href="/examples" {...allExamplesLink} style={{ marginLeft: 0 }}>
        Examples →
      </Link>
    </div>
  )
}

const showcaseCell = style(col, {
  padding: { default: 24, sm: 18 },
  gap: 14,
  justifyContent: 'space-between',
})

const previewBox = style({
  position: 'relative',
  width: '100%',
  aspectRatio: '16 / 10',
  borderRadius: 12,
  overflow: 'hidden',
  backgroundColor: '#121212',
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--borderColor)',
})

const showcaseTitle = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 19,
  lineHeight: '24px',
  letterSpacing: -0.3,
  fontWeight: 600,
  color: 'var(--color12)',
})

const showcaseDesc = style({
  fontFamily: 'var(--font-body)',
  fontSize: 14.5,
  lineHeight: '21px',
  color: 'var(--color11)',
  margin: 0,
})

const showcaseActionBtn = style(row, {
  alignItems: 'center',
  gap: 6,
  height: 34,
  paddingInline: 14,
  borderRadius: 999,
  borderWidth: 0,
  backgroundColor: { default: 'var(--button-solid)', hover: 'var(--button-solid-hover)' },
  color: 'var(--button-solid-ink)',
  fontSize: 13,
  fontWeight: 600,
  cursor: 'pointer',
})

export function HomeLiveExamplesGrid() {
  const { openDemo } = useContext(DemoLauncherContext)

  return (
    <div
      className="home-grid"
      style={
        {
          '--columns': 3,
          '--mobile-columns': 1,
        } as React.CSSProperties
      }
    >
      <div {...showcaseCell}>
        <div style={{ display: 'flex', flexDirection: 'column', gap: 14 }}>
          <div
            {...previewBox}
            style={{ cursor: 'pointer', display: 'flex', alignItems: 'center', justifyContent: 'center', padding: 14, boxSizing: 'border-box' }}
            onClick={() => openDemo('oneamp')}
          >
            <img
              src="/hero/oneamp-xmms.webp"
              width={550}
              height={232}
              loading="lazy"
              decoding="async"
              alt="OneAmp music player"
              style={{ width: '92%', height: 'auto', imageRendering: 'pixelated', borderRadius: 4, boxShadow: '0 14px 34px rgba(0,0,0,0.5)' }}
            />
          </div>
          <div style={{ display: 'flex', flexDirection: 'column', gap: 6 }}>
            <span {...showcaseTitle}>OneAmp</span>
            <p {...showcaseDesc}>
              A skinnable music player packaged into one self-contained Stage canvas bundle, like Flash rebuilt on Skia and WebGPU.
            </p>
          </div>
        </div>
        <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'space-between', gap: 10 }}>
          <button type="button" {...showcaseActionBtn} onClick={() => openDemo('oneamp')}>
            <PlayGlyph />
            <span>Pop out player</span>
          </button>
        </div>
      </div>

      <div {...showcaseCell}>
        <div style={{ display: 'flex', flexDirection: 'column', gap: 14 }}>
          <div {...previewBox} style={{ cursor: 'pointer' }} onClick={() => openDemo('tidekeep')}>
            <img
              src="/hero/tidekeep.webp"
              width={680}
              height={425}
              loading="lazy"
              decoding="async"
              alt="Tidekeep 3D WebGPU game"
              style={{ width: '100%', height: '100%', objectFit: 'cover', display: 'block' }}
            />
          </div>
          <div style={{ display: 'flex', flexDirection: 'column', gap: 6 }}>
            <span {...showcaseTitle}>Tidekeep</span>
            <p {...showcaseDesc}>
              A 3D WebGPU tower-defense game written in TypeScript and WGSL, running live here and native at up to 240 fps.
            </p>
          </div>
        </div>
        <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'space-between', gap: 10 }}>
          <button type="button" {...showcaseActionBtn} onClick={() => openDemo('tidekeep')}>
            <PlayGlyph />
            <span>Play 3D game</span>
          </button>
        </div>
      </div>

      <div {...showcaseCell}>
        <div style={{ display: 'flex', flexDirection: 'column', gap: 14 }}>
          <Link href="/ui" className="text-underline-none" aria-label="One.UI controls">
            <div {...previewBox} style={{ backgroundColor: '#141414' }}>
              <img
                src="/hero/one-ui-controls.webp"
                width={730}
                height={420}
                loading="lazy"
                decoding="async"
                alt="One.UI text field, switch, checkbox, and slider"
                style={{ width: '100%', height: '100%', objectFit: 'cover', objectPosition: 'left top', display: 'block' }}
              />
            </div>
          </Link>
          <div style={{ display: 'flex', flexDirection: 'column', gap: 6 }}>
            <span {...showcaseTitle}>Native UI &amp; Shaders</span>
            <p {...showcaseDesc}>
              Adaptive dialogs, virtualized 10k lists, Liquid Glass, Markdown, Diff, and live WGSL shaders composited over native views.
            </p>
          </div>
        </div>
        <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'space-between', gap: 10 }}>
          <Link href="/ui" className="text-underline-none">
            <span {...showcaseActionBtn}>Explore UI</span>
          </Link>
        </div>
      </div>
    </div>
  )
}
