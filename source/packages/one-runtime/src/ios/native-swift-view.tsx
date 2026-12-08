import { useLayoutEffect, useRef } from 'react'
import { Box, NativeLeaf, type PeachInstance } from '../web/react-client'

type SwiftHostProps = {
  style?: unknown
  packageName: string
  view: string
  contractHash: string
  props: string
  fill: boolean
  onHostEvent?(event: { nativeEvent: { name: string; args: string } }): void
}
const handlers = new Map<
  number,
  {
    event: SwiftHostProps['onHostEvent']
  }
>()

declare global {
  var peachSwiftEvent: (node: string, name: string, args: string) => void
}
globalThis.peachSwiftEvent = (node, name, args) =>
  handlers.get(Number(node))?.event?.({ nativeEvent: { name, args } })

export function NativeSwiftView(props: SwiftHostProps) {
  const ref = useRef<PeachInstance>(null)
  const handler = useRef(props.onHostEvent)
  useLayoutEffect(() => {
    handler.current = props.onHostEvent
  })
  useLayoutEffect(() => {
    const node = ref.current!.node
    handlers.set(node, { event: (event) => handler.current?.(event) })
    __peachCall(
      'swiftView',
      node,
      props.packageName,
      props.view,
      props.contractHash,
      props.props,
      Number(props.fill),
    )
    return () => {
      handlers.delete(node)
    }
  }, [props.packageName, props.view, props.contractHash, props.props, props.fill])
  const Host = props.fill ? Box : NativeLeaf
  return <Host ref={ref} rnStyle={props.style} />
}
