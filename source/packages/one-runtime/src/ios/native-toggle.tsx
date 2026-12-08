import { containerListeners } from '@one/runtime/ios/container-events'
import { nativeAccessibility } from '@one/runtime/native/accessibility'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { useEffectEvent, useLayoutEffect, useRef } from 'react'

export type ToggleProps = {
  label: string
  value: boolean
  acknowledged: number
  revision: number
  hidesLabel?: boolean
  disabled?: boolean
  hint?: string
  onChange(value: boolean, count: number, revision: number): void
}

declare global {
  var peachControlEvent: (
    node: string,
    value: boolean,
    count: number,
    revision: number,
  ) => void
}
globalThis.peachControlEvent = (node, value, eventCount, revision) =>
  containerListeners.get(Number(node))?.({
    event: 'toggleChanged',
    payload: { value, eventCount, revision },
  })

export function NativeToggle(props: ToggleProps) {
  const ref = useRef<PeachInstance>(null)
  const onChange = useEffectEvent(props.onChange)
  useLayoutEffect(() => {
    const node = ref.current?.node
    if (!node) return
    containerListeners.set(node, ({ event, payload }) => {
      if (event !== 'toggleChanged') return
      const { value, eventCount, revision } = payload
      if (
        typeof value === 'boolean' &&
        typeof eventCount === 'number' &&
        typeof revision === 'number'
      )
        onChange(value, eventCount, revision)
    })
    __peachCall(
      'toggle',
      node,
      props.label,
      Number(props.value),
      props.acknowledged,
      props.revision,
      Number(props.hidesLabel ?? false),
      Number(props.disabled ?? false),
      props.hint ?? '',
    )
    return () => {
      containerListeners.delete(node)
    }
  }, [
    props.label,
    props.value,
    props.acknowledged,
    props.revision,
    props.hidesLabel,
    props.disabled,
    props.hint,
  ])
  return (
    <NativeLeaf ref={ref} accessibility={nativeAccessibility({ accessible: false })} />
  )
}
