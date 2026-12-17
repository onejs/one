import { existsSync, readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { fnv1a32 } from '@one/runtime/globals/fnv1a'

export const CONFORMANCE_WATCHMAN_DISABLED_ENV = {
  USE_WATCHMAN: '0',
  WATCHMAN_DISABLE: '1',
} as const

export const LOCAL_CONFORMANCE_IOS_SIM_SUFFIX = '-Conformance-local'
export const CONFORMANCE_LIVE_ONE_PREFLIGHT_ENV = 'CONFORMANCE_LIVE_ONE_PREFLIGHT'

export type ConformancePlatform = 'ios' | 'android'

export const PINNED_ANDROID_RUNTIME = '17'

// native and peach share this default grep, so both run the same contract unless an operator narrows it.
export const ANDROID_NATIVE_ORACLE_CASE_NAMES = [
  'TextVerticalMetricsCase',
  'TextInputMatrixCase',
] as const
export const ANDROID_NATIVE_ORACLE_DEFAULT_GREP =
  ANDROID_NATIVE_ORACLE_CASE_NAMES.join('|')

// library host: same runtime, its own app identity and third-party acceptance flow.
export const ANDROID_LIBRARY_NATIVE_ORACLE_CASE_NAMES = [
  'AndroidThirdPartyAcceptanceCase',
] as const
export const ANDROID_LIBRARY_NATIVE_ORACLE_DEFAULT_GREP =
  ANDROID_LIBRARY_NATIVE_ORACLE_CASE_NAMES.join('|')

type EnvLike = Record<string, string | undefined>

// the oracle must capture on a fixed iOS: native chrome shifts between releases, and a moved oracle silently re-baselines as a regression.
// a runner on another iOS fails loudly. IOS_RUNTIME overrides it per run.
export const PINNED_IOS_RUNTIME = '27.0'

// the xcode every stored Verified oracle was captured with. a stored-oracle restore keys on it, so a
// host without xcode (a linux peach leg) finds the same oracles a capture mac files.
export const PINNED_ORACLE_XCODE = 'Xcode 27.1 Build version 27A9269'

// every capture mac keeps that xcode installed, under whatever app name its install used; a
// verified capture finds it by build and selects it itself, so the fleet's xcode-select
// default can move on without moving the oracles
const PINNED_ORACLE_BUILD = PINNED_ORACLE_XCODE.split(' ').at(-1)!

export function installedXcodeDeveloperDir(build: string) {
  for (const app of readdirSync('/Applications').filter((name) =>
    /^Xcode.*\.app$/.test(name),
  )) {
    const plist = join('/Applications', app, 'Contents/version.plist')
    if (
      existsSync(plist) &&
      readFileSync(plist, 'utf8').includes(`<string>${build}</string>`)
    )
      return join('/Applications', app, 'Contents/Developer')
  }
  throw new Error(`Xcode build ${build} is not installed under /Applications`)
}

export const pinnedOracleDeveloperDir = () =>
  installedXcodeDeveloperDir(PINNED_ORACLE_BUILD)

// the same lookup for a shell on another mac
export const PINNED_ORACLE_DEVELOPER_DIR_SHELL = `"$(dirname "$(grep -l '<string>${PINNED_ORACLE_BUILD}</string>' /Applications/Xcode*.app/Contents/version.plist | head -1)")/Developer"`

// a linux peach leg runs no xcode
export function selectPinnedOracleXcode() {
  if (process.platform === 'darwin')
    process.env.DEVELOPER_DIR = pinnedOracleDeveloperDir()
}

export function assertPinnedOracleXcode(xcode: string) {
  if (xcode !== PINNED_ORACLE_XCODE)
    throw new Error(
      `Verified Swift natives require ${PINNED_ORACLE_XCODE}; found ${xcode}`,
    )
}

// every runtime a stored oracle may be captured on. a published grade stays valid under its own runtime and is never silently regraded.
// removing one invalidates the cases still captured on it, so it happens only with the recapture that empties it.
export const ALLOWED_IOS_ORACLE_RUNTIMES = ['26.4', '27.0', '27.1'] as const

export type AllowedIosOracleRuntime = (typeof ALLOWED_IOS_ORACLE_RUNTIMES)[number]

export function isAllowedIosOracleRuntime(
  version: string | undefined,
): version is AllowedIosOracleRuntime {
  return ALLOWED_IOS_ORACLE_RUNTIMES.some((allowed) => allowed === version)
}

// canonical version ("26.4"), never a full name or auto/latest, which cannot be recorded as a baseline.
// publish and the proof-drift env guard must agree with what ensure-ios-sim booted, so this is the one shared resolver.
export function resolvePinnedIosRuntimeVersion(env: EnvLike = process.env): string {
  const requested = env.IOS_RUNTIME?.trim()
  if (!requested || ['auto', 'latest'].includes(requested.toLowerCase())) {
    return PINNED_IOS_RUNTIME
  }
  return requested.replace(/^iOS\s+/i, '').trim()
}

// dark is an explicit second capture, recorded per checkpoint. unknown values throw, so a typo never runs a light proof.
export function resolveOracleColorScheme(env: EnvLike = process.env): 'light' | 'dark' {
  const appearance = env.APPEARANCE?.trim()
  if (!appearance || appearance === 'light') return 'light'
  if (appearance === 'dark') return 'dark'
  throw new Error(
    `APPEARANCE must be light or dark, got ${JSON.stringify(env.APPEARANCE)}`,
  )
}

// the device matrix and the peach runner both read this, so both enforce one contract: unset or empty is 0, else a non-negative integer.
export function parseSootsimPortOffset(env: EnvLike = process.env): number {
  const raw = env.SOOTSIM_PORT_OFFSET
  if (raw == null || raw === '') return 0
  const parsed = Number(raw)
  if (!Number.isInteger(parsed) || parsed < 0) {
    throw new Error(`SOOTSIM_PORT_OFFSET must be a non-negative integer; got ${raw}`)
  }
  return parsed
}

// simctl's only handle on a device is its name, so every simulator this repo creates carries the marker, and ensure-ios-sim refuses one without it.
// the disk half of the simulator leak: a device no marker can find is never aged out, and its data container stays forever.
export const IOS_SIM_NAME_MARKER = '-Conformance'

// conformance-sim-cleanup selects on this and ensure-ios-sim enforces it; they must stay one rule.
export function isRepoOwnedIosSimName(name: string) {
  return name.includes(IOS_SIM_NAME_MARKER)
}

// fail the run rather than create a device nothing can age out. the operator's intent is legitimate; only the name is wrong.
export function assertRepoOwnedIosSimSuffix(deviceName: string, suffix: string) {
  if (isRepoOwnedIosSimName(`${deviceName}${suffix}`)) return
  const suggestion = suffix.startsWith('-')
    ? `${IOS_SIM_NAME_MARKER}${suffix}`
    : `${IOS_SIM_NAME_MARKER}-${suffix}`
  throw new Error(
    `IOS_SIM_SUFFIX=${JSON.stringify(suffix)} would create "${deviceName}${suffix}", ` +
      `which scripts/conformance/sim-cleanup.ts cannot find. every simulator this ` +
      `repo creates must carry ${JSON.stringify(IOS_SIM_NAME_MARKER)} in its name so ` +
      `an unused device can be aged out instead of holding its data container ` +
      `forever. use IOS_SIM_SUFFIX=${JSON.stringify(suggestion)}.`,
  )
}

export function conformanceIosSimSuffix(seed: string) {
  return `-Conformance-${fnv1a32(seed).toString(36)}`
}

// the conformance simulator name is decided here only. an explicit IOS_SIM_SUFFIX always wins. a run with a seed (matrix --out, proof --input) gets a simulator derived from it; an unseeded caller shares the stable local one.
// seeding lets concurrent runs proceed: run-detox.sh's per-UDID lock queues runs that share a simulator, so they must not share one by accident. a seeded simulator is a throwaway clone, deleted by its run (conformance-sim-teardown.ts).
// an empty suffix means unset: it would name the operator's own "iPhone 16", a device the lane must not install onto.
export function defaultConformanceIosSimSuffix(
  seed: string | undefined,
  env: EnvLike = process.env,
) {
  const explicit = env.IOS_SIM_SUFFIX
  if (explicit != null && explicit !== '') return explicit
  if (!seed) return LOCAL_CONFORMANCE_IOS_SIM_SUFFIX
  return conformanceIosSimSuffix(seed)
}

// per-run native Metro port base. run-detox.sh's fixed base 8091 let concurrent sessions reap each other's Metro and serve the wrong project's bundle.
// the base derives from the run seed, so each run gets its own, and reruns of one --out stay stable (a reused DETOX app build still matches).
// each suite draws from its own range in steps of 6: core 8300..8678, library 10300..10678. run-detox scans upward only when the base is occupied.
// both ranges clear the app, demo metro, legacy 8091/8092 and contrast dev ports.
const CONFORMANCE_METRO_RANGE_START = { core: 8300, library: 10300 } as const

export function conformanceMetroPortBase(
  seed: string,
  suite: 'core' | 'library',
): number {
  return CONFORMANCE_METRO_RANGE_START[suite] + (fnv1a32(`${seed}:${suite}`) % 64) * 6
}

export function defaultConformanceMetroPortBase(
  seed: string,
  suite: 'core' | 'library',
  env: EnvLike = process.env,
): number {
  const explicit =
    suite === 'core'
      ? env.RN_CONFORMANCE_METRO_PORT_BASE
      : env.RN_LIBRARY_CONFORMANCE_METRO_PORT_BASE
  if (explicit != null && explicit !== '') {
    const parsed = Number(explicit)
    if (Number.isInteger(parsed) && parsed > 0) return parsed
  }
  return conformanceMetroPortBase(seed, suite)
}

// every native lane launcher must set this, or two runs of one suite share a port and reap each other's Metro. ios takes a base it scans upward from; android takes the port itself.
export function nativeMetroPortEnv(
  seed: string,
  suite: 'core' | 'library',
  platform: 'ios' | 'android',
  explicitBase: number | null | undefined = null,
): Record<string, string> {
  const base = explicitBase ?? defaultConformanceMetroPortBase(seed, suite)
  if (platform === 'android') {
    return {
      [suite === 'core'
        ? 'RN_CONFORMANCE_METRO_PORT'
        : 'RN_LIBRARY_CONFORMANCE_METRO_PORT']: String(base),
    }
  }
  return {
    [suite === 'core'
      ? 'RN_CONFORMANCE_METRO_PORT_BASE'
      : 'RN_LIBRARY_CONFORMANCE_METRO_PORT_BASE']: String(base),
  }
}

// set by --wait: the runtime build waits for builder admission and the simulator claim waits out the machine cap.
export const CONFORMANCE_RUNTIME_BUILD_WAIT_ENV = 'CONFORMANCE_RUNTIME_BUILD_WAIT'
export const CONFORMANCE_KITCHEN_SINK_RUNTIME_ENV = 'CONFORMANCE_KITCHEN_SINK_RUNTIME'

export function conformanceEnv<T extends Record<string, string | undefined>>(
  env: T,
): T & typeof CONFORMANCE_WATCHMAN_DISABLED_ENV {
  return {
    ...env,
    ...CONFORMANCE_WATCHMAN_DISABLED_ENV,
  }
}
