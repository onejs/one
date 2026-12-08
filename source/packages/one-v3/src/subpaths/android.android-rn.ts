import { androidControls } from '../platform/androidControls'
import { Color } from '../platform/color/index.native'

export const Android = Object.freeze({ ...androidControls, Color: Color.android })
