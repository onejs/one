import { useEffectEvent, useLayoutEffect, useReducer, useRef, useState } from 'react'
import type {
  WindowsControls,
  WindowsControlLayout,
} from '../../../one-v3/src/desktop/windowsControlTypes'

const listeners = new Map<number, (name: string, payload: unknown) => void>()

declare global {
  var peachWindowsControlEvent:
    | ((node: number, name: string, payload: string) => void)
    | undefined
}

globalThis.peachWindowsControlEvent = (node, name, payload) =>
  listeners.get(node)?.(name, JSON.parse(payload))

type ControlProps = WindowsControlLayout & {
  spec:
    | { kind: 'button'; label: string; disabled?: boolean }
    | { kind: 'toggle'; label: string; value: boolean; disabled?: boolean }
    | { kind: 'scroll'; text: string; label?: string }
    | { kind: 'menu'; label: string; items: readonly string[]; disabled?: boolean }
  event?: (name: string, payload: unknown) => void
}

function Control({ spec, event, style, id }: ControlProps) {
  const anchor = useRef<HTMLDivElement>(null)
  const node = useRef<number | null>(null)
  const [size, setSize] = useState({ width: 0, height: 0 })
  const [toggles, toggled] = useReducer((count: number) => count + 1, 0)
  const encoded = JSON.stringify(spec)
  function resize(width: number, height: number) {
    setSize((old) =>
      old.width === width && old.height === height ? old : { width, height },
    )
  }
  const receive = useEffectEvent((name: string, payload: unknown) => {
    if (name === 'size') {
      if (
        payload &&
        typeof payload === 'object' &&
        'width' in payload &&
        'height' in payload &&
        typeof payload.width === 'number' &&
        typeof payload.height === 'number'
      )
        resize(payload.width, payload.height)
      return
    }
    // WinUI flips the switch before notifying us, even if the app keeps its value.
    if (name === 'toggle') toggled()
    event?.(name, payload)
  })
  useLayoutEffect(() => {
    const element = anchor.current
    if (!element || !('node' in element) || typeof element.node !== 'number') return
    const handle = element.node
    node.current = handle
    listeners.set(handle, receive)
    return () => {
      listeners.delete(handle)
      node.current = null
      __peachCall('removeWindowsControl', handle)
    }
  }, [])
  useLayoutEffect(() => {
    if (node.current === null) return
    resize(...__peachCall('windowsControl', node.current, spec.kind, encoded))
  }, [spec.kind, encoded, toggles])
  // the page's focus and the control's follow each other, so tab reaches it in page order
  function focus(command: 'focus' | 'blur') {
    if (node.current !== null)
      __peachCall('textInputCommand', node.current, command, '[]')
  }
  return (
    <div
      id={id}
      ref={anchor}
      tabIndex={spec.kind === 'scroll' || spec.disabled ? undefined : 0}
      onFocus={() => focus('focus')}
      onBlur={() => focus('blur')}
      style={{ outline: 'none', ...size, ...style }}
    />
  )
}

export const Button: WindowsControls['Button'] = ({
  label,
  disabled,
  onPress,
  ...layout
}) => {
  return (
    <Control
      {...layout}
      spec={{ kind: 'button', label, disabled }}
      event={(name) => {
        if (name === 'press') onPress?.()
      }}
    />
  )
}

export const Toggle: WindowsControls['Toggle'] = ({
  label,
  value,
  disabled,
  onChange,
  ...layout
}) => {
  return (
    <Control
      {...layout}
      spec={{ kind: 'toggle', label, value, disabled }}
      event={(name, payload) => {
        if (
          name === 'toggle' &&
          payload &&
          typeof payload === 'object' &&
          'value' in payload &&
          typeof payload.value === 'boolean'
        )
          onChange?.(payload.value)
      }}
    />
  )
}

export const Scroll: WindowsControls['Scroll'] = ({
  text,
  label,
  onScroll,
  ...layout
}) => {
  return (
    <Control
      {...layout}
      spec={{ kind: 'scroll', label, text }}
      event={(name, payload) => {
        if (
          name === 'scroll' &&
          payload &&
          typeof payload === 'object' &&
          'offset' in payload &&
          typeof payload.offset === 'number'
        )
          onScroll?.(payload.offset)
      }}
    />
  )
}

export const Menu: WindowsControls['Menu'] = ({
  label,
  items,
  disabled,
  onSelect,
  ...layout
}) => {
  return (
    <Control
      {...layout}
      spec={{ kind: 'menu', label, items, disabled }}
      event={(name, payload) => {
        if (
          name === 'select' &&
          payload &&
          typeof payload === 'object' &&
          'index' in payload &&
          typeof payload.index === 'number'
        )
          onSelect?.(payload.index)
      }}
    />
  )
}
