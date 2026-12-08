import { Children, isValidElement, type ReactElement } from 'react'
import { assertOneNativeChildren } from './containerChildren.native'
import {
  Map as GeneratedMap,
  MapCompass,
  MapPitchToggle,
  MapUserLocationButton,
} from './generated/Controls.native'
import type { MapWithControlsProps } from './mapControls'

// a map control operates on the map it is composed into, so the adapter keeps
// anything else out with a javascript stack before Fabric ever mounts it. the
// native insertChild preconditions as the backstop.
const accepted = 'iOS.MapCompass, iOS.MapPitchToggle, or iOS.MapUserLocationButton'

export function Map({ children, ...props }: MapWithControlsProps): ReactElement {
  if (children !== undefined) {
    assertOneNativeChildren(children, 'iOS.Map')
    for (const child of Children.toArray(children)) {
      if (child === null || child === undefined || typeof child === 'boolean') continue
      if (
        !isValidElement(child) ||
        (child.type !== MapCompass &&
          child.type !== MapPitchToggle &&
          child.type !== MapUserLocationButton)
      )
        throw new Error(`iOS.Map accepts ${accepted} elements as direct children`)
    }
  }
  return <GeneratedMap {...props}>{children}</GeneratedMap>
}
