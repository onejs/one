import {
  useCallback,
  useEffect,
  useRef,
  useState,
  type PointerEvent,
  type ReactNode,
} from 'react'
import { renderPart, stateAttributes } from './parts'
import {
  readSwipeable,
  type SwipeableActionProps,
  type SwipeableActionsProps,
  type SwipeEdge,
} from './swipeableTypes'

const threshold = 8
// a theme sets the release motion with --one-swipe-motion on any ancestor
const duration = 'var(--one-swipe-motion, 160ms ease-out)'

type Drag = {
  id: number
  x: number
  y: number
  start: number
  position: number
  rtl: boolean
  captured: boolean
  width: number
  strips: Record<SwipeEdge, { width: number; first: number }>
}

function measureStrip(strip: HTMLDivElement | null) {
  const first = strip?.firstElementChild
  return {
    width: strip?.offsetWidth ?? 0,
    first: first instanceof HTMLElement ? first.offsetWidth : 0,
  }
}

export function Root({ children }: { children: ReactNode }) {
  const { edges, row } = readSwipeable(children, Actions, Action)
  const root = useRef<HTMLDivElement>(null)
  const leading = useRef<HTMLDivElement>(null)
  const trailing = useRef<HTMLDivElement>(null)
  const pointer = useRef<Drag>(null)
  const suppressClick = useRef(false)
  const [rtl, setRtl] = useState(false)
  const [position, setPosition] = useState(0)
  const [dragging, setDragging] = useState(false)
  const [openEdge, setOpenEdge] = useState<SwipeEdge>()

  const close = useCallback(() => {
    pointer.current = null
    setDragging(false)
    setOpenEdge(undefined)
    setPosition(0)
  }, [])

  useEffect(() => {
    if (!openEdge && !dragging) return
    const dismissOutside = (event: globalThis.PointerEvent) => {
      if (event.target instanceof Node && !root.current?.contains(event.target)) close()
    }
    const dismissOnScroll = () => close()
    document.addEventListener('pointerdown', dismissOutside, true)
    document.addEventListener('scroll', dismissOnScroll, true)
    window.addEventListener('scroll', dismissOnScroll)
    return () => {
      document.removeEventListener('pointerdown', dismissOutside, true)
      document.removeEventListener('scroll', dismissOnScroll, true)
      window.removeEventListener('scroll', dismissOnScroll)
    }
  }, [openEdge, dragging, close])

  if (!edges.leading.actions.length && !edges.trailing.actions.length) return row

  function edgeAt(position: number, rtl: boolean): SwipeEdge {
    return position > 0 !== rtl ? 'leading' : 'trailing'
  }

  function down(event: PointerEvent<HTMLDivElement>) {
    if (!event.isPrimary || event.button !== 0) return
    if (
      event.target instanceof Element &&
      event.target.closest('input, textarea, select, [contenteditable]')
    )
      return
    pointer.current = {
      id: event.pointerId,
      x: event.clientX,
      y: event.clientY,
      start: position,
      position,
      rtl,
      captured: false,
      width: 0,
      strips: {
        leading: { width: 0, first: 0 },
        trailing: { width: 0, first: 0 },
      },
    }
  }

  function move(event: PointerEvent<HTMLDivElement>) {
    const drag = pointer.current
    if (!drag || drag.id !== event.pointerId) return
    const delta = event.clientX - drag.x
    if (!drag.captured) {
      const vertical = Math.abs(event.clientY - drag.y)
      if (vertical > threshold && vertical >= Math.abs(delta)) {
        pointer.current = null
        return
      }
      if (Math.abs(delta) < threshold) return
      const rowIsRtl = getComputedStyle(event.currentTarget).direction === 'rtl'
      if (!openEdge && !edges[edgeAt(drag.start + delta, rowIsRtl)].actions.length) return
      setRtl(rowIsRtl)
      drag.rtl = rowIsRtl
      drag.width = root.current!.clientWidth
      drag.strips = {
        leading: measureStrip(leading.current),
        trailing: measureStrip(trailing.current),
      }
      event.currentTarget.setPointerCapture(event.pointerId)
      drag.captured = true
      setDragging(true)
      setOpenEdge(undefined)
    }
    const offset = drag.start + delta
    const edge = edgeAt(offset, drag.rtl)
    const width =
      edges[edge].actions.length && edges[edge].fullSwipe
        ? drag.width
        : drag.strips[edge].width
    drag.position = Math.sign(offset) * Math.min(width, Math.abs(offset))
    setPosition(drag.position)
  }

  function up(event: PointerEvent<HTMLDivElement>) {
    const drag = pointer.current
    if (!drag || drag.id !== event.pointerId) return
    pointer.current = null
    if (!drag.captured) {
      if (openEdge) {
        suppressClick.current = true
        close()
      }
      return
    }
    suppressClick.current = true
    setDragging(false)
    const edge = edgeAt(drag.position, drag.rtl)
    const { actions, fullSwipe } = edges[edge]
    const distance = Math.abs(drag.position)
    const shelf = drag.strips[edge]
    if (actions.length && fullSwipe && distance >= drag.width / 2) {
      close()
      actions[0].onAction()
    } else if (shelf.first > 0 && distance > shelf.first / 4) {
      setOpenEdge(edge)
      setPosition(Math.sign(drag.position) * Math.min(shelf.width, drag.width))
    } else {
      close()
    }
  }

  function cancel(event: PointerEvent<HTMLDivElement>) {
    if (pointer.current?.id === event.pointerId) close()
  }

  return (
    <div
      ref={root}
      style={{
        position: 'relative',
        minWidth: 0,
        overflow: 'hidden',
        userSelect: dragging ? 'none' : undefined,
      }}
      onKeyDown={(event) => {
        if (event.key === 'Escape' && openEdge) close()
      }}
      onPointerDownCapture={() => {
        suppressClick.current = false
      }}
      onClickCapture={(event) => {
        if (!suppressClick.current || event.detail === 0) return
        suppressClick.current = false
        event.preventDefault()
        event.stopPropagation()
      }}
    >
      {(['leading', 'trailing'] satisfies SwipeEdge[]).map((edge) => {
        const actions = edges[edge].actions
        if (!actions.length) return null
        const left = (edge === 'leading') !== rtl
        const hidden = `max(0px, calc(100% - ${Math.max(0, left ? position : -position)}px))`
        return (
          <div
            key={edge}
            ref={edge === 'leading' ? leading : trailing}
            aria-hidden={openEdge !== edge}
            style={{
              position: 'absolute',
              insetBlock: 0,
              ...(edge === 'leading' ? { insetInlineStart: 0 } : { insetInlineEnd: 0 }),
              display: 'flex',
              flexDirection: edge === 'leading' ? 'row' : 'row-reverse',
              pointerEvents: openEdge === edge ? 'auto' : 'none',
              clipPath: left ? `inset(0 ${hidden} 0 0)` : `inset(0 0 0 ${hidden})`,
              transition: dragging ? undefined : `clip-path ${duration}`,
            }}
          >
            {actions.map(({ title, onAction, ios: _, ...action }, index) => (
              <ActionButton
                key={index}
                {...action}
                focusable={openEdge === edge}
                onPress={() => {
                  close()
                  onAction()
                }}
              >
                {title}
              </ActionButton>
            ))}
          </div>
        )
      })}
      <div
        style={{
          position: 'relative',
          touchAction: 'pan-y pinch-zoom',
          transform: `translateX(${position}px)`,
          transition: dragging ? undefined : `transform ${duration}`,
        }}
        onDragStart={(event) => event.preventDefault()}
        onPointerDown={down}
        onPointerMove={move}
        onPointerLeave={() => {
          if (!pointer.current?.captured) pointer.current = null
        }}
        onPointerUp={up}
        onPointerCancel={cancel}
        // taking capture here releases the capture a touch's target held from
        // its press, and that release bubbles up as well
        onLostPointerCapture={(event) => {
          if (event.target === event.currentTarget) cancel(event)
        }}
      >
        {row}
      </div>
    </div>
  )
}

// a skinned action takes its look from the skin, and only an explicit color from here
function ActionButton({
  color,
  destructive = false,
  skin,
  focusable,
  onPress,
  children,
}: Omit<SwipeableActionProps, 'onAction' | 'ios'> & {
  focusable: boolean
  onPress: () => void
}) {
  return renderPart(
    'button',
    { destructive },
    {
      ...stateAttributes({ destructive }),
      type: 'button',
      tabIndex: focusable ? 0 : -1,
      style: skin
        ? color
          ? { backgroundColor: color }
          : undefined
        : {
            paddingInline: 12,
            minWidth: 56,
            backgroundColor: color ?? (destructive ? '#b3261e' : 'ButtonFace'),
            color: destructive && !color ? 'white' : 'ButtonText',
            border: 0,
            font: 'inherit',
          },
      onClick: onPress,
      children,
    },
    { skin },
    'swipeable.action',
  )
}

export function Actions(_: SwipeableActionsProps) {
  return null
}

export function Action(_: SwipeableActionProps) {
  return null
}
