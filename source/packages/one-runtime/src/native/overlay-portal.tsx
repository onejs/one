import { PortalHost, usePortalHost, usePortalReplaced } from '../web/portal'
import { Box } from '../web/react-client'
import type { ReactNode } from 'react'

type OverlayProps = { style?: unknown; children?: ReactNode }

export function OverlayPortalHost({
  name,
  style,
  children,
}: OverlayProps & { name: string }) {
  return (
    <PortalHost name={name} rnStyle={[style, { pointerEvents: 'box-none' }]}>
      {children}
    </PortalHost>
  )
}

export function OverlayPortal({
  style,
  hostName,
  name,
  children,
}: OverlayProps & { hostName?: string; name?: string }) {
  const host = usePortalHost(hostName)
  const replaced = usePortalReplaced(name)
  return (
    <Box
      portalTarget={host}
      rnStyle={[
        style,
        host && {
          position: 'absolute',
          left: 0,
          top: 0,
          width: '100%',
          height: '100%',
        },
        { pointerEvents: 'box-none', ...(replaced && { display: 'none' }) },
      ]}
    >
      {children}
    </Box>
  )
}
