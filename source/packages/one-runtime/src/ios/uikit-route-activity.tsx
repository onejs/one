import {
  HostInactiveBoundary,
  type InactiveMode,
} from '../../../one-v3/src/router/inactive'
import { style } from '../web/client'
import { Box } from '../web/react-client'
import type { ReactNode } from 'react'

const visible = style.ordinal('display', 'flex')
const fillSpace = [style.number('flex', 1)]

// the uikit controller hides an inactive route, so its content keeps its display
export function UIKitRouteActivity({
  inactive,
  active,
  children,
  fill = true,
}: {
  inactive: InactiveMode
  active: boolean
  children: ReactNode
  fill?: boolean
}) {
  return (
    <HostInactiveBoundary hidden={!active} inactive={inactive}>
      <Box style={fill ? fillSpace : undefined} hiddenDisplay={visible}>
        {children}
      </Box>
    </HostInactiveBoundary>
  )
}
