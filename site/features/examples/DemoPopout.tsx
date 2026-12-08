'use client'

import { Link, style } from 'one'
import { Dialog } from 'one/ui'
import { useEffect, useRef, useState } from 'react'
import { col, row } from '~/features/site/styles'

export type DemoId = 'oneamp' | 'tidekeep'

type DemoMeta = {
  id: DemoId
  title: string
  subtitle: string
  src: string
  preview: string
  docsHref: string
  docsLabel: string
  aspect: string
  defaultWidth: number
  defaultHeight: number
}

export const DEMOS: Record<DemoId, DemoMeta> = {
  oneamp: {
    id: 'oneamp',
    title: 'OneAmp',
    subtitle: 'Skinnable music player with live audio, 10-band EQ, playlist, and CRT shader.',
    src: '/demos/oneamp/index.html?compact=1',
    preview: '/hero/oneamp-xmms.webp',
    docsHref: '/docs/stage-and-skins',
    docsLabel: 'Stage & skins docs',
    aspect: '16 / 10',
    defaultWidth: 440,
    defaultHeight: 540,
  },
  tidekeep: {
    id: 'tidekeep',
    title: 'Tidekeep',
    subtitle: '3D WebGPU tower-defense game built on one/game with zero external game engines.',
    src: '/demos/tidekeep/index.html',
    preview: '/hero/tidekeep.webp',
    docsHref: '/docs/game',
    docsLabel: '3D & games docs',
    aspect: '16 / 10',
    defaultWidth: 960,
    defaultHeight: 620,
  },
}

function PlayIcon({ size = 13 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 16 16" fill="currentColor" aria-hidden="true">
      <path d="M4.2 2.6a.9.9 0 0 1 1.35-.77l8.2 5.15a.9.9 0 0 1 0 1.54l-8.2 5.15a.9.9 0 0 1-1.35-.77V2.6Z" />
    </svg>
  )
}

function CloseIcon() {
  return (
    <svg width={14} height={14} viewBox="0 0 16 16" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" aria-hidden="true">
      <path d="M4 4l8 8M12 4l-8 8" />
    </svg>
  )
}

function ExpandIcon() {
  return (
    <svg width={13} height={13} viewBox="0 0 16 16" fill="none" stroke="currentColor" strokeWidth="1.6" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
      <path d="M9.5 2.5h4v4M6.5 13.5h-4v-4M13.5 2.5 9 7M2.5 13.5 7 9" />
    </svg>
  )
}

export function FloatingOneAmpWindow({ onClose }: { onClose: () => void }) {
  const [offset, setOffset] = useState({ x: 0, y: 0 })
  const dragRef = useRef<{ startX: number; startY: number; origX: number; origY: number } | null>(
    null,
  )

  useEffect(() => {
    const onMove = (e: PointerEvent) => {
      const d = dragRef.current
      if (!d) return
      setOffset({ x: d.origX + (e.clientX - d.startX), y: d.origY + (e.clientY - d.startY) })
    }
    const onUp = () => {
      dragRef.current = null
    }
    window.addEventListener('pointermove', onMove)
    window.addEventListener('pointerup', onUp)
    return () => {
      window.removeEventListener('pointermove', onMove)
      window.removeEventListener('pointerup', onUp)
    }
  }, [])

  return (
    <aside
      aria-label="OneAmp live player"
      className="demo-floating-window"
      style={{
        transform: `translate3d(${offset.x}px, ${offset.y}px, 0)`,
      }}
    >
      <div
        className="demo-window-bar"
        onPointerDown={(e) => {
          if ((e.target as HTMLElement).closest('button, a')) return
          dragRef.current = {
            startX: e.clientX,
            startY: e.clientY,
            origX: offset.x,
            origY: offset.y,
          }
        }}
      >
        <div style={{ display: 'flex', alignItems: 'center', gap: 8, minWidth: 0 }}>
          <span className="demo-live-dot" aria-hidden="true" />
          <span style={{ fontSize: 13, fontWeight: 600, color: '#f5f5f5' }}>OneAmp</span>
          <span style={{ fontSize: 12, color: 'rgba(255,255,255,0.52)' }}>Live player</span>
        </div>
        <div style={{ display: 'flex', alignItems: 'center', gap: 4 }}>
          <button
            type="button"
            className="demo-win-btn"
            aria-label="Close OneAmp"
            onClick={onClose}
          >
            <CloseIcon />
          </button>
        </div>
      </div>

      <div
        style={{
          display: 'block',
          width: '100%',
          height: 490,
          background: '#121212',
        }}
      >
        <iframe
          src="/demos/oneamp/index.html?compact=1"
          title="OneAmp live music player"
          allow="autoplay"
          style={{ width: '100%', height: '100%', border: 0, display: 'block' }}
        />
      </div>
    </aside>
  )
}

export function TidekeepModal({ onClose }: { onClose: () => void }) {
  const [expanded, setExpanded] = useState(false)

  return (
    <Dialog.Root
      open
      onOpenChange={(open) => {
        if (!open) onClose()
      }}
      presentation="card"
    >
      <Dialog.Viewport className="demo-dialog-viewport" aria-label="Tidekeep live 3D game">
        <Dialog.Backdrop className="demo-modal-backdrop" />
        <Dialog.Popup
          className="demo-modal-frame"
          style={{
            width: expanded ? 'min(96vw, 1360px)' : 'min(92vw, 980px)',
            height: expanded ? 'min(92vh, 860px)' : 'min(82vh, 660px)',
          }}
        >
          <div className="demo-window-bar">
            <div style={{ display: 'flex', alignItems: 'center', gap: 10, minWidth: 0 }}>
              <span className="demo-live-dot" aria-hidden="true" />
              <span style={{ fontSize: 13.5, fontWeight: 600, color: '#f5f5f5' }}>Tidekeep</span>
              <span style={{ fontSize: 12, color: 'rgba(255,255,255,0.55)' }}>
                3D WebGPU game built on one/game
              </span>
            </div>
            <div style={{ display: 'flex', alignItems: 'center', gap: 6 }}>
              <Link
                href="/docs/game"
                className="demo-win-link text-underline-none"
                onClick={onClose}
              >
                Read one/game docs
              </Link>
              <button
                type="button"
                className="demo-win-btn"
                aria-label={expanded ? 'Restore window size' : 'Expand game window'}
                onClick={() => setExpanded((v) => !v)}
              >
                <ExpandIcon />
              </button>
              <Dialog.Close className="demo-win-btn" aria-label="Close Tidekeep">
                <CloseIcon />
              </Dialog.Close>
            </div>
          </div>
          <div style={{ flex: 1, minHeight: 0, background: '#141a38', position: 'relative' }}>
            <iframe
              src="/demos/tidekeep/index.html"
              title="Tidekeep live 3D WebGPU game"
              style={{ width: '100%', height: '100%', border: 0, display: 'block' }}
            />
          </div>
        </Dialog.Popup>
      </Dialog.Viewport>
    </Dialog.Root>
  )
}

const inlineFrame = style(col, {
  borderRadius: 16,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--borderColor)',
  backgroundColor: 'var(--color2)',
  overflow: 'hidden',
  marginBlock: 20,
})

const inlineHeader = style(row, {
  alignItems: 'center',
  justifyContent: 'space-between',
  gap: 12,
  paddingInline: 18,
  paddingBlock: 12,
  borderBottomWidth: 1,
  borderBottomStyle: 'solid',
  borderBottomColor: 'var(--borderColor)',
  flexWrap: 'wrap',
})

export function InlineAppDemo({
  demo,
  height = 480,
  compact = false,
  priority = false,
}: {
  demo: DemoId
  height?: number
  compact?: boolean
  priority?: boolean
}) {
  const meta = DEMOS[demo]
  const [launched, setLaunched] = useState(false)

  return (
    <div {...inlineFrame}>
      <div
        {...inlineHeader}
        style={compact ? { flexWrap: 'nowrap', paddingBlock: 10, paddingInline: 16 } : undefined}
      >
        <div style={{ display: 'flex', flexDirection: 'column', gap: 2, minWidth: 0, flex: '1 1 0' }}>
          <span
            style={{
              fontFamily: 'var(--font-heading)',
              fontSize: 14.5,
              fontWeight: 600,
              color: 'var(--color12)',
            }}
          >
            {compact ? (launched ? 'Running live' : 'Preview') : meta.title}
          </span>
          {!compact ? <span style={{ fontSize: 13, color: 'var(--color10)' }}>{meta.subtitle}</span> : null}
        </div>
        <div style={{ display: 'flex', alignItems: 'center', gap: 8, flexShrink: 0 }}>
          {launched ? (
            <button
              type="button"
              onClick={() => setLaunched(false)}
              style={{
                border: '1px solid var(--borderColor)',
                borderRadius: 999,
                padding: '6px 12px',
                fontSize: 12.5,
                fontWeight: 500,
                background: 'var(--color1)',
                color: 'var(--color11)',
                cursor: 'pointer',
              }}
            >
              Stop demo
            </button>
          ) : (
            <button
              type="button"
              onClick={() => setLaunched(true)}
              style={{
                display: 'inline-flex',
                alignItems: 'center',
                gap: 6,
                border: 0,
                borderRadius: 999,
                padding: '7px 14px',
                fontSize: 13,
                fontWeight: 600,
                background: '#141208',
                color: '#ffffff',
                cursor: 'pointer',
              }}
            >
              <PlayIcon />
              <span>Launch live</span>
            </button>
          )}
        </div>
      </div>

      {launched ? (
        <div style={{ width: '100%', height, background: '#121212' }}>
          <iframe
            src={meta.src}
            title={`${meta.title} live demo`}
            allow="autoplay"
            style={{ width: '100%', height: '100%', border: 0, display: 'block' }}
          />
        </div>
      ) : (
        <div
          style={{
            position: 'relative',
            width: '100%',
            height: Math.min(height, 360),
            background: '#121212',
            display: 'flex',
            alignItems: 'center',
            justifyContent: 'center',
            overflow: 'hidden',
            cursor: 'pointer',
          }}
          onClick={() => setLaunched(true)}
        >
          <img
            src={meta.preview}
            width={demo === 'oneamp' ? 550 : 680}
            height={demo === 'oneamp' ? 232 : 425}
            fetchPriority={priority ? 'high' : undefined}
            loading={priority ? undefined : 'lazy'}
            decoding="async"
            alt={`${meta.title} preview`}
            style={{
              width: demo === 'oneamp' ? '82%' : '100%',
              height: demo === 'oneamp' ? 'auto' : '100%',
              maxWidth: demo === 'oneamp' ? 460 : '100%',
              objectFit: demo === 'oneamp' ? 'contain' : 'cover',
              imageRendering: demo === 'oneamp' ? 'pixelated' : 'auto',
              borderRadius: demo === 'oneamp' ? 6 : 0,
              boxShadow: demo === 'oneamp' ? '0 20px 50px rgba(0,0,0,0.45)' : 'none',
            }}
          />
        </div>
      )}
    </div>
  )
}
