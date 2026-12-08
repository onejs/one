import { callAndroidService } from '../androidService'
import type { AppIconEntry } from './types'

export type { AppIconEntry } from './types'

function list(): AppIconEntry[] {
  const raw = process.env.ONE_APP_ICONS
  if (!raw) return []
  const entries: Array<{ name?: string; android: string }> = JSON.parse(raw)
  return entries.map(({ name, android }) => ({
    name,
    preview: { uri: android, width: 64, height: 64 },
  }))
}

export const AppIcon = Object.freeze({
  list,
  isSupported: () => callAndroidService<boolean>('AppIcon', 'isSupported'),
  getCurrentName: () =>
    callAndroidService<string | null>('AppIcon', 'getCurrentName').then(
      (name) => name ?? undefined,
    ),
  setIcon: (name?: string): Promise<void> =>
    callAndroidService('AppIcon', 'setIcon', { name }),
})
