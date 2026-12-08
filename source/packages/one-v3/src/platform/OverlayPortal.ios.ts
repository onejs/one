import { OverlayPortal } from '@one/runtime/native/overlay-portal'
import { usePortalHost, usePortalHostRef } from '@one/runtime/web/portal'
import {
  createElement,
  type CSSProperties,
  type ReactNode,
  type ReactElement,
} from 'react'

type PortalLayout = { style?: CSSProperties; children?: ReactNode }

export function Portal({
  children,
  ...props
}: PortalLayout & { hostName?: string; name?: string }): ReactElement {
  const host = usePortalHost(props.hostName)
  return createElement(
    OverlayPortal,
    props,
    createElement(
      'div',
      { style: { display: 'contents', pointerEvents: host ? 'auto' : undefined } },
      children,
    ),
  )
}

// a css element, so a positioned host paints in tree order among its positioned
// siblings as on the web; css pointer-events none still lets content that sets
// auto take touches
export function PortalHost({
  name,
  style,
  children,
}: PortalLayout & { name: string }): ReactElement {
  return createElement(
    'div',
    { ref: usePortalHostRef(name), style: { ...style, pointerEvents: 'none' } },
    children,
  )
}
