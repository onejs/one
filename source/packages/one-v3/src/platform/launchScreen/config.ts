// the splash facts the native resources do not carry, injected as one define
// by the plain native compiler (one-native-engine nativeCompiler.ts). the literal member
// expression is what define replaces.
export type LaunchScreenConfig = {
  width: number
  cover: boolean
  backgroundImage: boolean
  backgroundColor?: string
  darkBackgroundColor?: string
}

export function readLaunchScreenConfig(): LaunchScreenConfig | null {
  const raw = process.env.ONE_LAUNCH_SCREEN
  return typeof raw === 'string' && raw !== '' ? JSON.parse(raw) : null
}
