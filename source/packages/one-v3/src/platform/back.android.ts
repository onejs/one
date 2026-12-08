import { addAndroidBackHandler as addBackHandler } from '@one/runtime/android/navigation'

export const addAndroidBackHandler: (handler: () => void) => () => void = addBackHandler
