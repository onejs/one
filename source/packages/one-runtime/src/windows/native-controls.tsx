import { useLayoutEffect, useRef, useState } from 'react'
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
  const [size, setSize] = useState({ width: 0, height: 0 })
  const encoded = JSON.stringify(spec)
  useLayoutEffect(() => {
    const element = anchor.current
    if (!element || !('node' in element) || typeof element.node !== 'number') return
    const node = element.node
    return () => __peachCall('removeWindowsControl', node)
  }, [])
  useLayoutEffect(() => {
    const element = anchor.current
    if (!element || !('node' in element) || typeof element.node !== 'number') return
    const [width, height] = __peachCall(
      'windowsControl',
      element.node,
      spec.kind,
      encoded,
    )
    setSize((old) =>
      old.width === width && old.height === height ? old : { width, height },
    )
  }, [spec.kind, encoded])
  useLayoutEffect(() => {
    const element = anchor.current
    if (!element || !('node' in element) || typeof element.node !== 'number') return
    const node = element.node
    listeners.set(node, (name, payload) => {
      if (name === 'size') {
        if (
          payload &&
          typeof payload === 'object' &&
          'width' in payload &&
          'height' in payload &&
          typeof payload.width === 'number' &&
          typeof payload.height === 'number'
        ) {
          const { width, height } = payload
          setSize((old) =>
            old.width === width && old.height === height ? old : { width, height },
          )
        }
        return
      }
      event?.(name, payload)
    })
    return () => void listeners.delete(node)
  }, [event])
  return <div id={id} ref={anchor} style={{ ...size, ...style }} />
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
