import NativePortalHost from '../specs/OneNativePortalHostViewNativeComponent.native'
import NativePortal from '../specs/OneNativePortalViewNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import type { PortalProps, PortalHostProps } from './portalTypes'
export type { PortalProps, PortalHostProps } from './portalTypes'
export function Portal({ hostName = '', name = '', ...props }: PortalProps) {
  return <NativePortal {...nativeViewProps(props)} hostName={hostName} name={name} />
}
// the native host is never a touch target itself (OneNativePortalHostView
// hitTest, OnePortalHost's BOX_NONE), so a full-screen host blocks nothing.
export function PortalHost(props: PortalHostProps) {
  return <NativePortalHost {...nativeViewProps(props)} />
}
