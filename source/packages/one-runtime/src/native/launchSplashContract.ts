export type LaunchSplashAppearance = {
  backgroundColor: string
  backgroundImageUrl: string | undefined
  imageUrl: string | undefined
  imageWidth: number
  cover: boolean
  bounds?: {
    left: number
    top: number
    width: number
    height: number
    sourceWidth: number
    sourceHeight: number
  }
}

declare global {
  var __peachLaunchSplash: Record<'light' | 'dark', LaunchSplashAppearance> | undefined
}
