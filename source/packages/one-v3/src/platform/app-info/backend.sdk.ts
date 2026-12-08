import { Bundle } from './sdk'
import type { InstalledApp } from './types'

export function readAppInfo(): InstalledApp {
  const bundle = Bundle.main
  const string = (key: string) => {
    const value = bundle.object(key)
    return typeof value === 'string' ? value : null
  }
  return {
    version: string('CFBundleShortVersionString'),
    build: string('CFBundleVersion'),
    applicationId: string('CFBundleIdentifier'),
  }
}
