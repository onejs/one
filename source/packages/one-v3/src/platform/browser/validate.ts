import type { BrowserAuthSessionOptions, BrowserOpenOptions } from './types'

const knownPresentationStyles: readonly string[] = [
  'automatic',
  'currentContext',
  'formSheet',
  'fullScreen',
  'overCurrentContext',
  'overFullScreen',
  'pageSheet',
]

// shared argument checks: identical checks and messages on web and native.
export function assertBrowserUrl(url: unknown, verb: string): asserts url is string {
  if (typeof url !== 'string' || url.length === 0) {
    throw new Error(`${verb}: url must be a non-empty string`)
  }
}

export function assertRedirectUrl(
  redirectUrl: unknown,
  verb: string,
): asserts redirectUrl is string | null | undefined {
  if (
    redirectUrl !== undefined &&
    redirectUrl !== null &&
    typeof redirectUrl !== 'string'
  ) {
    throw new Error(`${verb}: redirectUrl must be a string or null`)
  }
}

function assertOptionalString(options: object, key: string, verb: string) {
  const value: unknown = Reflect.get(options, key)
  if (value !== undefined && typeof value !== 'string') {
    throw new Error(`${verb}: ${key} must be a string`)
  }
}

function assertOptionalBoolean(options: object, key: string, verb: string) {
  const value: unknown = Reflect.get(options, key)
  if (value !== undefined && typeof value !== 'boolean') {
    throw new Error(`${verb}: ${key} must be a boolean`)
  }
}

const knownColorSchemes: readonly string[] = ['system', 'light', 'dark']

export function assertOpenOptions(
  options: unknown,
  verb: string,
): asserts options is BrowserOpenOptions | undefined {
  if (options === undefined) return
  if (!options || typeof options !== 'object') {
    throw new Error(`${verb}: options must be an object`)
  }
  const presentationStyle =
    'presentationStyle' in options ? options.presentationStyle : undefined
  const colorScheme = 'colorScheme' in options ? options.colorScheme : undefined
  if (
    presentationStyle !== undefined &&
    (typeof presentationStyle !== 'string' ||
      !knownPresentationStyles.includes(presentationStyle))
  ) {
    throw new Error(
      `${verb}: unknown presentationStyle ${JSON.stringify(presentationStyle)}`,
    )
  }
  if (
    colorScheme !== undefined &&
    (typeof colorScheme !== 'string' || !knownColorSchemes.includes(colorScheme))
  ) {
    throw new Error(`${verb}: unknown colorScheme ${JSON.stringify(colorScheme)}`)
  }
  assertOptionalString(options, 'browserPackage', verb)
  assertOptionalString(options, 'toolbarColor', verb)
  assertOptionalString(options, 'secondaryToolbarColor', verb)
  assertOptionalString(options, 'controlsColor', verb)
  assertOptionalBoolean(options, 'showTitle', verb)
}

export function assertAuthOptions(
  options: unknown,
  verb: string,
): asserts options is BrowserAuthSessionOptions | undefined {
  assertOpenOptions(options, verb)
  if (options === undefined) return
  assertOptionalBoolean(options, 'preferEphemeralSession', verb)
}
