import { useId, type ReactNode } from 'react'
import { Portal } from '../platform/ui/Portal'
import { Slot } from './routeContext'

export { navigateNativeRoute } from './nativeRouteNavigation'
export { useParams } from './hooks'

export function NativeLayout({ render }: { render: (slotName: string) => ReactNode }) {
  const slotName = `one-route-${useId()}`
  return (
    <>
      {render(slotName)}
      <Portal hostName={slotName}>
        <Slot />
      </Portal>
    </>
  )
}
