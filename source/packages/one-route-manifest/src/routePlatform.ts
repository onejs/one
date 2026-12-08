export type RenderMode = 'spa' | 'ssg' | 'ssr'
export type RoutePlatform =
  | 'web'
  | 'ios'
  | 'android'
  | 'macos'
  | 'linux'
  | 'windows'
  | 'native'

export function platformSuffixes(platform: string): string[] {
  if (platform === 'web') return ['web']
  if (platform === 'macos' || platform === 'linux' || platform === 'windows')
    return [platform, 'desktop', 'native']
  if (platform === 'desktop') return ['desktop', 'native']
  return platform === 'native' ? ['native'] : [platform, 'native']
}
