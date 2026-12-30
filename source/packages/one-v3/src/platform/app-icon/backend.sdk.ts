import { Bundle } from 'one/ios/Foundation/Bundle'
import { UIApplication } from 'one/ios/UIKit/UIApplication'
import { oneError, type OneError } from '../errors'
import type { OneErrorCode } from '../errorCodes'

let changing = false

function failure(code: OneErrorCode, detail: string): OneError {
  return oneError(code, `AppIcon.setIcon: ${detail}`)
}

const backend = {
  async isSupported(): Promise<boolean> {
    return (await UIApplication.shared).supportsAlternateIcons
  },
  async getCurrentName(): Promise<string | undefined> {
    return (await (await UIApplication.shared).alternateIconName) ?? undefined
  },
  async setIcon(name?: string): Promise<void> {
    if (name !== undefined) {
      const icons: unknown = Bundle.main.object('CFBundleIcons')
      const alternateIcons =
        icons && typeof icons === 'object' && 'CFBundleAlternateIcons' in icons
          ? icons.CFBundleAlternateIcons
          : undefined
      if (
        !alternateIcons ||
        typeof alternateIcons !== 'object' ||
        !Object.hasOwn(alternateIcons, name)
      ) {
        throw failure('E_APP_ICON_INPUT', `unknown alternate icon ${name}`)
      }
    }
    const app = await UIApplication.shared
    if (!(await app.supportsAlternateIcons)) {
      throw failure('E_APP_ICON_UNAVAILABLE', 'alternate icons are unavailable')
    }
    if ((await app.applicationState) !== 'active') {
      throw failure('E_APP_ICON_INACTIVE', 'app must be active')
    }
    if (changing) throw failure('E_APP_ICON_BUSY', 'another icon change is in progress')
    changing = true
    try {
      if ((await app.alternateIconName) === (name ?? null)) return
      await app.setAlternateIconName(name).catch((error: unknown) => {
        throw failure(
          'E_APP_ICON_CHANGE',
          error instanceof Error ? error.message : String(error),
        )
      })
    } finally {
      changing = false
    }
  },
}

export function appIconNative() {
  return backend
}
