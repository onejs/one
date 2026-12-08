import { androidControls } from '../platform/androidControls'
import { MaterialColor } from '../platform/color/materialColor.ui.android'

export const Android: Readonly<typeof androidControls & { Color: typeof MaterialColor }> =
  Object.freeze({ ...androidControls, Color: MaterialColor })
