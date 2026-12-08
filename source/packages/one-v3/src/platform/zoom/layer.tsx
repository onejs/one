import { useEffectEvent, useLayoutEffect, useRef, useState, type ReactNode } from 'react'
import { Values, type Value } from '../values'
import { provideZoomLayer } from './layerSlot'
import { zoomSource } from './registry'

// every channel shares one spring, so channels released from rest together stay
// proportional through the whole move, the way one transform would.
const travel = { stiffness: 260, damping: 28, mass: 1 }
const fade = { stiffness: 520, damping: 46, mass: 1 }

type Frame = {
  x: number
  y: number
  scaleX: number
  scaleY: number
  innerY: number
  radius: number
  content: number
  cover: number
  scrim: number
}
const expanded: Frame = {
  x: 0,
  y: 0,
  scaleX: 1,
  scaleY: 1,
  innerY: 1,
  radius: 0,
  content: 1,
  cover: 0,
  scrim: 1,
}
const channels: readonly (keyof Frame)[] = [
  'x',
  'y',
  'scaleX',
  'scaleY',
  'innerY',
  'radius',
  'content',
  'cover',
  'scrim',
]

function showInTopLayer(node: HTMLDivElement | null) {
  if (node && !node.matches(':popover-open')) node.showPopover()
}

// fills the window, growing out of the zoom source on open and shrinking back into
// it on close. a copy of the source crossfades with the content, standing in for the
// hidden source the whole way.
export function ZoomLayer({
  source: id,
  closing,
  onClosed,
  children,
}: {
  source: string
  closing: boolean
  onClosed(): void
  children: ReactNode
}) {
  const box = useRef<HTMLDivElement>(null)
  const [motion] = useState(
    (): Record<keyof Frame, Value<number>> => ({
      x: Values.value(expanded.x),
      y: Values.value(expanded.y),
      scaleX: Values.value(expanded.scaleX),
      scaleY: Values.value(expanded.scaleY),
      innerY: Values.value(expanded.innerY),
      radius: Values.value(expanded.radius),
      content: Values.value(expanded.content),
      cover: Values.value(expanded.cover),
      scrim: Values.value(expanded.scrim),
    }),
  )
  const [cover] = useState(() => ({
    children: zoomSource(id)?.children,
    left: Values.value(0),
    top: Values.value(0),
    width: Values.value(0),
    height: Values.value(0),
  }))
  const settle = useEffectEvent(onClosed)
  const started = useRef(false)
  useLayoutEffect(
    () => () => {
      zoomSource(id)?.opacity.set(1)
    },
    [id],
  )
  useLayoutEffect(() => {
    const source = zoomSource(id)
    const target = box.current!.getBoundingClientRect()
    const rect = source?.element.getBoundingClientRect()
    const scaleX = rect?.width ? rect.width / target.width : 0.92
    const scaleY = rect?.height ? rect.height / target.height : 0.92
    const collapsed: Frame = {
      x: rect ? rect.left + rect.width / 2 - (target.left + target.width / 2) : 0,
      y: rect ? rect.top + rect.height / 2 - (target.top + target.height / 2) : 0,
      scaleX,
      scaleY,
      innerY: scaleX / scaleY,
      radius: 12 / Math.min(scaleX, scaleY),
      content: 0,
      cover: 1,
      scrim: 0,
    }
    const [from, to] = closing ? [expanded, collapsed] : [collapsed, expanded]
    let current = true
    // a reversal mid-flight springs on from wherever the frame is, at its speed
    if (!started.current) {
      started.current = true
      Values.batch(() => {
        for (const key of channels) motion[key].set(from[key])
        source?.opacity.set(0)
        if (rect) {
          cover.left.set(-rect.width / 2)
          cover.top.set(-rect.height / 2)
          cover.width.set(rect.width)
          cover.height.set(rect.height)
        }
      })
    }
    // on open the content arrives and the copy leaves quickly; on close both move with the frame
    const settled = Promise.all(
      channels.map((key) =>
        motion[key].setSource(
          Values.spring(to[key], {
            ...((key === 'content' || key === 'cover') && !closing ? fade : travel),
            velocity: motion[key].velocity(),
          }),
        ),
      ),
    )
    void settled.then(() => {
      if (current && closing) settle()
    })
    return () => {
      current = false
    }
  }, [id, closing, motion, cover])

  return (
    // a popover only to reach the top layer above the whole window, so it drops
    // the popover's own box
    <div
      popover="manual"
      ref={showInTopLayer}
      style={{
        position: 'fixed',
        top: 0,
        right: 0,
        bottom: 0,
        left: 0,
        width: '100%',
        height: '100%',
        maxWidth: 'none',
        maxHeight: 'none',
        margin: 0,
        padding: 0,
        border: 0,
        background: 'transparent',
        color: 'inherit',
        overflow: 'visible',
        pointerEvents: closing ? 'none' : 'auto',
      }}
    >
      <div
        style={{
          position: 'absolute',
          top: 0,
          right: 0,
          bottom: 0,
          left: 0,
          backgroundColor: 'rgba(0,0,0,0.18)',
        }}
        motion={{ opacity: motion.scrim }}
      />
      <div
        ref={box}
        style={{
          position: 'absolute',
          top: 0,
          right: 0,
          bottom: 0,
          left: 0,
          overflow: 'hidden',
        }}
        motion={{
          x: motion.x,
          y: motion.y,
          scaleX: motion.scaleX,
          scaleY: motion.scaleY,
          borderRadius: motion.radius,
        }}
      >
        <div
          style={{
            position: 'absolute',
            top: 0,
            right: 0,
            bottom: 0,
            left: 0,
          }}
          motion={{ scaleY: motion.innerY }}
        >
          <div
            style={{
              position: 'absolute',
              top: 0,
              right: 0,
              bottom: 0,
              left: 0,
              display: 'flex',
              flexDirection: 'column',
            }}
            motion={{ opacity: motion.content }}
          >
            {children}
          </div>
        </div>
      </div>
      {cover.children === undefined ? null : (
        // the copy keeps the source's size and rides the frame's center
        <div
          style={{ position: 'absolute', left: '50%', top: '50%', pointerEvents: 'none' }}
          motion={{
            x: motion.x,
            y: motion.y,
            marginLeft: cover.left,
            marginTop: cover.top,
            width: cover.width,
            height: cover.height,
            opacity: motion.cover,
          }}
        >
          {cover.children}
        </div>
      )}
    </div>
  )
}

export interface ZoomPresentationProps {
  // the Zoom.Source id the content grows out of
  source: string
  open: boolean
  children: ReactNode
}

// content opened in place from a Zoom.Source, for surfaces that open an item
// without navigating. it stays mounted until the closing zoom lands.
export function ZoomPresentation({ source, open, children }: ZoomPresentationProps) {
  const [shown, setShown] = useState(open)
  if (open && !shown) setShown(true)
  if (!shown) return null
  return (
    <ZoomLayer source={source} closing={!open} onClosed={() => setShown(false)}>
      {children}
    </ZoomLayer>
  )
}

provideZoomLayer(ZoomLayer)
