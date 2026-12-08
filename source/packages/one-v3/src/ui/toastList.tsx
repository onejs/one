import './ui.css'
import {
  createElement,
  useCallback,
  useLayoutEffect,
  useRef,
  type ComponentType,
  type ReactElement,
} from 'react'
import { style } from '../style'
import { Action, Close, Content, Description, Title } from './toastContent'
import type { CSSProperties } from '../jsx'
import type { PartProps } from './parts'
import type { ToastStore } from './toastStore'
import type {
  ToastListProps,
  ToastObject,
  ToastPosition,
  ToastRootState,
  ToastSwipeDirection,
  ToastViewportProps,
} from './toastTypes'

// List's stack, shared by web and ios: the front card at the edge with up to
// four behind it, 8px apart and each 5% smaller, showing only the front card's
// height; expanded they spread 10px apart. each card swipes toward its edge, and
// on web also toward its side.

export const VIEWPORT_WIDTH = 360

export function viewportOffsets(offset: ToastViewportProps['offset'] = 16) {
  if (typeof offset === 'number')
    return { top: offset, right: offset, bottom: offset, left: offset }
  const { top = 16, right = 16, bottom = 16, left = 16 } = offset
  return { top, right, bottom, left }
}

const stackGap = 10
const stackStep = 8
const stack = style({
  position: 'relative',
  width: '100%',
  pointerEvents: 'none',
})
const positioner = style({
  position: 'absolute',
  left: 0,
  width: '100%',
  pointerEvents: 'none',
  transition: {
    default: 'transform 220ms cubic-bezier(.2,.75,.35,1)',
    'reduced-motion': 'none',
  },
})
const face = style({
  position: 'absolute',
  left: 0,
  width: '100%',
  boxSizing: 'border-box',
  backgroundColor: { default: '#fff', dark: '#262628' },
  border: '1px solid',
  borderColor: { default: '#e4e4e7', dark: '#3e3e42' },
  borderRadius: 16,
  boxShadow: { default: '0 4px 18px #18181b1f', dark: '0 4px 18px #0006' },
  pointerEvents: 'none',
})
const banner = style(face, {
  backgroundColor: { default: '#f8f8f9', dark: '#2c2c2e' },
  borderRadius: 24,
  borderCurve: 'continuous',
})
const cardMotion = style({
  transition: {
    default: 'transform 230ms cubic-bezier(.2,.75,.35,1), opacity 180ms ease-out',
    'reduced-motion': 'none',
  },
  opacity: { default: 1, starting: 0 },
})
const fromTop = style(cardMotion, {
  transform: { default: 'translateY(0px)', starting: 'translateY(-20px)' },
})
const fromBottom = style(cardMotion, {
  transform: { default: 'translateY(0px)', starting: 'translateY(20px)' },
})
const body = style({
  position: 'relative',
  zIndex: 1,
})
const content = style(body, {
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'center',
  gap: 12,
  padding: '12px 14px',
  minHeight: 52,
  boxSizing: 'border-box',
  color: { default: '#18181b', dark: '#fafafa' },
  fontFamily: 'system-ui, sans-serif',
})
const copy = style({
  flexGrow: 1,
  flexShrink: 1,
  minWidth: 0,
})
const title = style({
  margin: 0,
  fontSize: { default: 14, ios: 17 },
  lineHeight: { default: '20px', ios: '22px' },
  fontWeight: 600,
})
const description = style({
  margin: 0,
  fontSize: { default: 13, ios: 15 },
  lineHeight: { default: '18px', ios: '20px' },
  color: { default: '#52525b', dark: '#c5c5ca' },
})
const button = style({
  flexShrink: 0,
  color: 'inherit',
  backgroundColor: {
    default: '#18181b0d',
    hover: '#18181b17',
    dark: '#ffffff17',
    'dark:hover': '#ffffff23',
  },
  border: 0,
  borderRadius: 100,
  padding: '6px 10px',
  fontFamily: 'inherit',
  fontSize: 13,
  fontWeight: 600,
})
const close = style(button, {
  width: 28,
  height: 28,
  padding: 0,
  fontSize: 18,
  fontWeight: 400,
  lineHeight: '28px',
})

const slideOut = {
  up: 'translateY(-52px)',
  down: 'translateY(52px)',
  left: 'translateX(-52px)',
  right: 'translateX(52px)',
} satisfies Record<ToastSwipeDirection, string>

type RootComponent<State> = ComponentType<
  PartProps<State> & {
    toast: ToastObject
    swipeDirection?: ToastSwipeDirection | ToastSwipeDirection[]
  }
>

type Layout = {
  offset: number
  scale: number
  index: number
  faceHeight?: number
}

type CardSettings<State> = {
  Root: RootComponent<State>
  store: ToastStore
  top: boolean
  edge: ToastSwipeDirection
  directions: ToastSwipeDirection[]
  closeButton: boolean
  native: boolean
  renderItem: ToastListProps['renderItem']
}

export function ToastStack<State extends ToastRootState>({
  toasts,
  position,
  expanded,
  native,
  ...settings
}: Omit<CardSettings<State>, 'top' | 'edge' | 'directions'> & {
  toasts: ToastObject[]
  position: ToastPosition
  expanded: boolean
}) {
  const top = position.startsWith('top-')
  const edge = top ? 'up' : 'down'
  const directions: ToastSwipeDirection[] = [edge]
  if (!native && position.endsWith('-left')) directions.push('left')
  if (!native && position.endsWith('-right')) directions.push('right')
  const frontHeight = toasts.find(
    (toast) => toast.transitionStatus !== 'ending' && !toast.limited,
  )?.height
  const cards: ReactElement[] = []
  let index = 0
  let offset = 0
  for (const toast of toasts) {
    const behind = index > 0 && !expanded
    const layout: Layout = {
      index,
      offset: (top ? 1 : -1) * (expanded ? offset : index * stackStep),
      scale: behind ? 1 - Math.min(index, 4) * 0.05 : 1,
      faceHeight: behind ? frontHeight : undefined,
    }
    cards.push(
      <ToastCard
        key={toast.id}
        {...settings}
        toast={toast}
        layout={layout}
        top={top}
        edge={edge}
        directions={directions}
        native={native}
        expanded={expanded}
      />,
    )
    if (toast.transitionStatus !== 'ending' && !toast.limited) {
      index += 1
      offset += (toast.height ?? 0) + stackGap
    }
  }
  // the holder takes the stack's height, which also gives accessibility a frame
  return (
    <div
      {...stack}
      style={{
        height:
          index === 0
            ? 0
            : expanded
              ? offset - stackGap
              : (frontHeight ?? 52) + (index - 1) * stackStep,
        pointerEvents: expanded && index > 0 ? 'auto' : undefined,
      }}
    >
      {cards}
    </div>
  )
}

function ToastCard<State extends ToastRootState>({
  Root,
  store,
  toast,
  layout,
  top,
  edge,
  directions,
  closeButton,
  native,
  renderItem,
  expanded,
}: CardSettings<State> & { toast: ToastObject; layout: Layout; expanded: boolean }) {
  const ending = toast.transitionStatus === 'ending'
  const measure = useCallback(
    (node: HTMLElement | null) => {
      if (!node) return
      const observer = new ResizeObserver(([entry]) => {
        const height = entry?.borderBoxSize[0]?.blockSize
        if (height) store.measured(toast.id, height)
      })
      observer.observe(node, { box: 'border-box' })
      return () => observer.disconnect()
    },
    [store, toast.id],
  )
  // a leaving card keeps the place it had
  const settledLayout = useRef(layout)
  useLayoutEffect(() => {
    if (!ending) settledLayout.current = layout
  }, [ending, layout])
  const { offset, scale, index, faceHeight } = ending ? settledLayout.current : layout
  const behind = scale < 1
  const inactive = ending || !!toast.limited || behind
  const anchor = top ? 'top' : 'bottom'
  return (
    <div
      {...positioner}
      data-one-toast=""
      style={{
        [anchor]: 0,
        transform: `translateY(${offset}px) scale(${scale})`,
        transformOrigin: `center ${anchor}`,
        visibility: toast.limited ? 'hidden' : undefined,
        zIndex: ending ? 0 : 100 - index,
      }}
    >
      <Root
        ref={measure}
        toast={toast}
        swipeDirection={directions}
        // the card runs its own exit
        hidden={false}
        inert={inactive || undefined}
        aria-hidden={
          inactive || (toast.priority === 'high' && !native && !expanded) || undefined
        }
        style={{ pointerEvents: inactive ? 'none' : 'auto' }}
        render={(props, { swipeDirection }) => {
          const swipeExit: CSSProperties | undefined =
            ending && swipeDirection && !native
              ? {
                  transform:
                    'translate(var(--toast-swipe-movement-x), var(--toast-swipe-movement-y))',
                }
              : undefined
          const shown = { opacity: behind ? 0 : 1 }
          return createElement(
            'div',
            {
              ...props,
              style: swipeExit ? { ...props.style, ...swipeExit } : props.style,
            },
            <div
              {...(top ? fromTop : fromBottom)}
              style={
                ending
                  ? { opacity: 0, transform: slideOut[swipeDirection ?? edge] }
                  : undefined
              }
            >
              <div
                {...(native ? banner : face)}
                aria-hidden
                style={{ [anchor]: 0, height: faceHeight ?? '100%' }}
              />
              {renderItem ? (
                <div {...body} style={shown}>
                  {renderItem({ toast, index, handleClose: () => store.close(toast.id) })}
                </div>
              ) : (
                <Content {...content} style={shown}>
                  <div {...copy}>
                    <Title {...title} />
                    <Description {...description} />
                  </div>
                  <Action {...button} />
                  {closeButton && (
                    <Close {...close} aria-label="Dismiss notification">
                      ×
                    </Close>
                  )}
                </Content>
              )}
            </div>,
          )
        }}
      />
    </div>
  )
}
