// the native file each One subpath resolves to, relative to packages/one-v3. a
// subpath assembled per platform cannot follow package conditions: the plain
// and React Native builds of one platform share them.
export type NativeVariant =
  | 'ios'
  | 'android'
  | 'android-rn'
  | 'macos'
  | 'macos-rn'
  | 'linux'
  | 'linux-rn'
  | 'windows'

export function nativeVariant(
  platform: 'ios' | 'android' | 'macos' | 'linux' | 'windows',
  plain: boolean,
): NativeVariant {
  return platform === 'ios' || platform === 'windows' || plain
    ? platform
    : `${platform}-rn`
}

const gestures = 'src/platform/gestures.native.ts'
const values = 'src/platform/valueNamespace.ts'
const nativeDatabase = 'src/platform/database/index.native.ts'

export function nativeSubpaths(variant: NativeVariant): Record<string, string> {
  const platform = variant.replace(/-rn$/, '')
  return {
    'one/routes': 'src/routes.ts',
    'one/gestures': gestures,
    'one/values': values,
    'one/ui': `src/subpaths/ui.${variant}.ts`,
    'one/ios':
      platform === 'ios' ? 'src/subpaths/ios.ios.ts' : 'src/subpaths/ios.unsupported.ts',
    'one/android':
      platform === 'android'
        ? `src/subpaths/android.${variant}.ts`
        : 'src/subpaths/android.unsupported.ts',
    'one/macos':
      platform === 'macos'
        ? `src/subpaths/macos.${variant}.ts`
        : 'src/subpaths/macos.unsupported.ts',
    ...(variant === 'windows' && { 'one/desktop': 'src/subpaths/desktop.windows.ts' }),
    ...(platform !== 'linux' &&
      platform !== 'windows' && {
        'one/database':
          variant === 'android'
            ? 'src/platform/database/index.android.ts'
            : nativeDatabase,
      }),
    'one/widgets':
      platform === 'ios'
        ? 'src/platform/widgets/index.ios.ts'
        : variant === 'android'
          ? 'src/platform/widgets/plain.android.ts'
          : platform === 'macos'
            ? 'src/subpaths/widgets.macos.ts'
            : 'src/platform/widgets/index.ts',
  }
}
