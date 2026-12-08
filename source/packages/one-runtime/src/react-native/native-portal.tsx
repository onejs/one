import { nativeAccessibility } from '@one/runtime/native/accessibility'
import { PortalHost, usePortalHost, usePortalReplaced } from '@one/runtime/web/portal'
import { Box, type PeachInstance } from '@one/runtime/web/react-client'
import { useLayoutEffect, useRef, useSyncExternalStore } from 'react'
import type { ViewProps } from './View'

type PortalFrame = { name: string; x: number; width: number; height: number }
const listeners = new Set<() => void>()
const subscribe = (changed: () => void) => {
  listeners.add(changed)
  return () => listeners.delete(changed)
}
const snapshot = () =>
  process.env.VXRN_PLATFORM === 'android' ? '[]' : __peachCall('portalFrames')

declare global {
  var peachPortalFramesChanged: () => void
}
globalThis.peachPortalFramesChanged = () => {
  for (const changed of listeners) changed()
}

export function NativePortalHost({ name, ...props }: ViewProps & { name: string }) {
  return (
    <PortalHost
      name={name}
      accessibility={nativeAccessibility(props)}
      rnStyle={[props.style, { pointerEvents: 'box-none' }]}
    >
      {props.children}
    </PortalHost>
  )
}

export function NativePortal(props: ViewProps & { hostName: string; name: string }) {
  const instance = useRef<PeachInstance>(null)
  const host = usePortalHost(props.hostName)
  const source = useSyncExternalStore(subscribe, snapshot)
  const frames: PortalFrame[] | null = JSON.parse(source)
  const frame = host ? undefined : frames?.find((frame) => frame.name === props.hostName)
  const external = frame?.name ?? (!host && frames === null ? props.hostName : '')
  const replaced = usePortalReplaced(props.name)
  useLayoutEffect(() => {
    if (!external) return
    const node = instance.current!.node
    __peachCall('portal', node, external)
    return () => __peachCall('portal', node, '')
  }, [external])
  return (
    <Box
      ref={instance}
      portalTarget={host}
      accessibility={nativeAccessibility(props)}
      rnStyle={[
        props.style,
        host && { position: 'absolute', left: 0, top: 0, width: '100%', height: '100%' },
        frame && {
          position: 'absolute',
          left: frame.x,
          top: 0,
          width: frame.width,
          height: frame.height,
          overflow: 'hidden',
        },
        {
          pointerEvents: 'box-none',
          ...(replaced && { display: 'none' }),
        },
      ]}
    >
      {props.children}
    </Box>
  )
}
