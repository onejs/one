import { isRecord } from './is-record'
import type { NativeAppIdentity } from './native-app-identity'

export type { NativeAppIdentity }

const APPLIED_NATIVE_ROOT_MODULE_KEY = '__sootsim_native_root_module'
export const NATIVE_APP_IDENTITY_HEADER = 'Peach-Native-App-Identity'

export function readStatusBarInfoPlist(
  plist: unknown,
): Pick<NativeAppIdentity, 'statusBarHidden' | 'viewControllerBasedStatusBarAppearance'> {
  if (!isRecord(plist)) return {}
  const hidden = plist.UIStatusBarHidden
  const owner = plist.UIViewControllerBasedStatusBarAppearance
  // only the ownership flag accepts NSString.boolValue.
  const controllers =
    typeof owner === 'string'
      ? /^\s*(?:[yt]|[+-]?0*[1-9])/i.test(owner)
      : typeof owner === 'boolean' || typeof owner === 'number'
        ? Boolean(owner)
        : undefined
  return {
    ...(typeof hidden === 'boolean' ? { statusBarHidden: hidden } : {}),
    ...(controllers === undefined
      ? {}
      : { viewControllerBasedStatusBarAppearance: controllers }),
  }
}

declare global {
  var __sootsim_native_app_identity: NativeAppIdentity | null | undefined
}

const nativeAppIdentityListeners = new Set<() => void>()

export function subscribeNativeAppIdentity(listener: () => void): () => void {
  nativeAppIdentityListeners.add(listener)
  return () => {
    nativeAppIdentityListeners.delete(listener)
  }
}

// the one realm store every seam reads. set by the tenant boot before the
// guest evaluates, cleared on a boot without an identity so a previous app's
// identity can never leak into the next load.
export function applyNativeAppIdentity(identity: NativeAppIdentity | null): void {
  if (identity) globalThis.__sootsim_native_app_identity = identity
  else delete globalThis.__sootsim_native_app_identity
  for (const listener of nativeAppIdentityListeners) listener()
}

// an Android launcher activity names its root without a merged manifest, so the
// component travels apart from the identity that only a completed build supplies.
export function applyNativeRootModuleName(name: string | null): void {
  if (name) Reflect.set(globalThis, APPLIED_NATIVE_ROOT_MODULE_KEY, name)
  else Reflect.deleteProperty(globalThis, APPLIED_NATIVE_ROOT_MODULE_KEY)
}

export function getNativeRootModuleName(): string | undefined {
  const applied: unknown = Reflect.get(globalThis, APPLIED_NATIVE_ROOT_MODULE_KEY)
  return (
    getAppliedNativeAppIdentity()?.rootModuleName ??
    (typeof applied === 'string' ? applied : undefined)
  )
}

export function getAppliedNativeAppIdentity(): NativeAppIdentity | null {
  return globalThis.__sootsim_native_app_identity ?? null
}
