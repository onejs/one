import {
  Children,
  Component,
  cloneElement,
  isValidElement,
  useContext,
  useLayoutEffect,
  useRef,
  useState,
  type Key,
  type ReactElement,
  type ReactNode,
  type Ref,
  type RefCallback,
} from 'react'
import { startItemEffect, type ItemEffect } from './itemMotion'
import { ItemProjection } from './itemProjection'
import { animationsFinished } from './primitives/transitions'

// keeps a keyed child that leaves rendered, in its place and `hidden`, until the
// app's css exit on its element finishes, as Collapsible does for one panel. the
// exit is a transition with a discrete `display`, or a keyframe animation; the
// enter is `@starting-style`. a child that returns first drops `hidden` and its
// transition reverses.

type ChildRef = Ref<Element | null> | undefined
type Child = ReactElement<{ hidden?: boolean; ref?: ChildRef }>
// each exit is its own object, so the wait of an exit a returning child cut
// short cannot remove it when it leaves again
type Exit = { ref: RefCallback<Element | null> }
type Entry = { child: Child; exit?: Exit }

export type PresenceProps = {
  children?: ReactNode
  outOfFlow?: boolean
  exit?: ItemEffect
}

function presentChildren(children: ReactNode) {
  return Children.toArray(children).filter((child): child is Child =>
    isValidElement(child),
  )
}

// an exiting child keeps the index it had among the children shown last
function merge(
  shown: readonly Entry[],
  present: readonly Child[],
  leave: (child: Child) => Exit,
) {
  const keys = new Set<Key>(present.map((child) => child.key!))
  const merged: Entry[] = present.map((child) => ({ child }))
  shown.forEach((entry, index) => {
    if (keys.has(entry.child.key!)) return
    merged.splice(Math.min(index, merged.length), 0, {
      child: entry.child,
      exit: entry.exit ?? leave(entry.child),
    })
  })
  return merged
}

export function Presence({ children, outOfFlow, exit: effect }: PresenceProps) {
  const projection = useContext(ItemProjection)
  const [state, setState] = useState(() => ({
    source: children,
    entries: presentChildren(children).map((child): Entry => ({ child })),
  }))
  const elements = useRef(new Map<Exit, Element>())

  const remove = (exit: Exit) => {
    elements.current.delete(exit)
    setState((current) =>
      current.entries.some((entry) => entry.exit === exit)
        ? { ...current, entries: current.entries.filter((entry) => entry.exit !== exit) }
        : current,
    )
  }
  const leave = (child: Child): Exit => {
    const exit: Exit = {
      ref: (element) => {
        if (element) {
          elements.current.set(exit, element)
          const controller = new AbortController()
          void Promise.allSettled([
            element instanceof HTMLElement
              ? startItemEffect(effect, element, controller.signal)
              : undefined,
            animationsFinished(element),
          ]).then(() => {
            if (!controller.signal.aborted) remove(exit)
          })
          const own = child.props.ref
          const cleanup = typeof own === 'function' ? own(element) : undefined
          if (own && typeof own !== 'function') own.current = element
          return () => {
            controller.abort()
            elements.current.delete(exit)
            if (typeof cleanup === 'function') cleanup()
            else if (typeof own === 'function') own(null)
            else if (own) own.current = null
          }
        }
      },
    }
    return exit
  }

  let entries = state.entries
  if (children !== state.source) {
    entries = merge(state.entries, presentChildren(children), leave)
    setState({ source: children, entries })
  }

  // a child that forwards no ref gives its exit no element to wait on, so it ends at once
  useLayoutEffect(() => {
    if (outOfFlow) return
    for (const { exit } of entries) if (exit && !elements.current.has(exit)) remove(exit)
  })

  if (outOfFlow) {
    if (!entries.length) return null
    return (
      <div style={presenceFrame}>
        {entries.map(({ child, exit }) => (
          <PresenceFrame
            key={child.key}
            child={child}
            exit={exit}
            effect={effect}
            afterProjection={projection?.afterProjection}
            remove={remove}
          />
        ))}
      </div>
    )
  }
  return entries.map(({ child, exit }) =>
    exit ? cloneElement(child, { hidden: true, ref: exit.ref }) : child,
  )
}

const presenceFrame = { position: 'relative', display: 'flow-root' } as const
const exitingFrame = {
  position: 'absolute',
  display: 'flow-root',
  pointerEvents: 'none',
} as const

type FrameProps = Entry & {
  effect?: ItemEffect
  afterProjection?: (untilRemoved: AbortSignal) => PromiseLike<void>
  remove: (exit: Exit) => void
}

class PresenceFrame extends Component<FrameProps> {
  private element: HTMLDivElement | null = null
  private run?: AbortController

  private attach = (element: HTMLDivElement | null) => {
    this.element = element
  }

  getSnapshotBeforeUpdate(previous: FrameProps) {
    const element = this.element
    if (!this.props.exit || previous.exit || !element?.parentElement) return null
    const { left, top, width, height } = element.getBoundingClientRect()
    const parent = element.parentElement.getBoundingClientRect()
    return { left: left - parent.left, top: top - parent.top, width, height }
  }

  componentDidUpdate(
    previous: FrameProps,
    _: unknown,
    rect: { left: number; top: number; width: number; height: number } | null,
  ) {
    const { exit, effect, afterProjection, remove } = this.props
    const element = this.element
    if (exit === previous.exit || !element) return
    this.run?.abort()
    if (!exit) {
      for (const name of ['left', 'top', 'width', 'height'])
        element.style.removeProperty(name)
      return
    }
    if (rect) {
      for (const [name, value] of Object.entries(rect)) {
        element.style.setProperty(name, `${value}px`)
      }
    }
    const { signal } = (this.run = new AbortController())
    void Promise.allSettled([
      startItemEffect(effect, element, signal),
      animationsFinished(element),
      afterProjection?.(signal),
    ]).then(() => {
      if (!signal.aborted) remove(exit)
    })
  }

  componentWillUnmount() {
    this.run?.abort()
  }

  render() {
    const { child, exit } = this.props
    return (
      <div
        ref={this.attach}
        style={exit ? exitingFrame : presenceFrame}
        data-exiting={exit ? '' : undefined}
        inert={exit ? true : undefined}
      >
        {child}
      </div>
    )
  }
}
