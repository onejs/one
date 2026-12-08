import type { WebViewProps } from '../viewAttributes'
import type { ReactNode } from 'react'
export type PortalProps = WebViewProps & {
  hostName?: string
  name?: string
  children: ReactNode
}
export type PortalHostProps = WebViewProps & { name: string; children?: ReactNode }
