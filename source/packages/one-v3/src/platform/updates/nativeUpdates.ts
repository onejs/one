import { oneError, type OneError } from '../errors'
import { rethrowNativeError } from '../nativeError'
import { assertStagedListener, parseUpdateManifest } from './validate'
import type {
  OneUpdates,
  OneUpdatesCheckResult,
  OneUpdatesFetchResult,
} from '../specs/OneUpdates.nitro'
import type {
  UpdateManifest,
  UpdatesApi,
  UpdatesCheckResult,
  UpdatesFetchResult,
  UpdatesStagedSubscription,
} from './types'

function disabledError(verb: string): OneError {
  return oneError(
    'E_UPDATES_DISABLED',
    `Updates.${verb}: updates are disabled in this build.`,
  )
}

// the running update's driver: the Nitro object, or the Android boot's
export type UpdatesDriver = Omit<
  OneUpdates,
  '__type' | 'name' | 'toString' | 'equals' | 'dispose'
>
export type AndroidUpdatesDriver = UpdatesDriver & { startupFailed(): void }

declare global {
  // installed by the compiled Android boot; an update's own JavaScript reads it
  // eslint-disable-next-line no-var
  var __oneAndroidUpdates: AndroidUpdatesDriver | undefined
}

// native sets manifestJson exactly when an update is available.
function toCheckResult({
  type,
  manifestJson,
}: OneUpdatesCheckResult): UpdatesCheckResult {
  if (type === 'available' && manifestJson !== undefined)
    return { type, manifest: parseUpdateManifest(manifestJson) }
  if (type === 'available') throw new Error('Updates.check: available without a manifest')
  return { type }
}

// native sets manifestJson exactly when an update was fetched.
function toFetchResult({
  type,
  manifestJson,
}: OneUpdatesFetchResult): UpdatesFetchResult {
  if (type === 'fetched' && manifestJson !== undefined)
    return { type, manifest: parseUpdateManifest(manifestJson) }
  if (type === 'fetched') throw new Error('Updates.fetch: fetched without a manifest')
  return { type }
}

// the launcher selects the bundle before js starts, so metadata is fixed until reload.
export function createNativeUpdates(
  readRunning: () => UpdatesDriver | undefined,
): UpdatesApi {
  function check(): Promise<UpdatesCheckResult> {
    const running = readRunning()
    if (!running) return Promise.reject(disabledError('check'))
    return running.check().then(toCheckResult, rethrowNativeError)
  }

  function fetch(): Promise<UpdatesFetchResult> {
    const running = readRunning()
    if (!running) return Promise.reject(disabledError('fetch'))
    return running.fetch().then(toFetchResult, rethrowNativeError)
  }

  function getStaged(): UpdateManifest | null {
    const running = readRunning()
    if (!running) return null
    const stagedJson = running.getStagedJson()
    return stagedJson === undefined ? null : parseUpdateManifest(stagedJson)
  }

  function addStagedListener(
    listener: (staged: UpdateManifest | null) => void,
  ): UpdatesStagedSubscription {
    assertStagedListener(listener)
    const running = readRunning()
    if (!running) return { remove: () => {} }
    const remove = running.addStagedListener((stagedJson) => {
      listener(stagedJson === undefined ? null : parseUpdateManifest(stagedJson))
    })
    return { remove: () => remove() }
  }

  function reload(): Promise<void> {
    const running = readRunning()
    if (!running) return Promise.reject(disabledError('reload'))
    return running.reload().catch(rethrowNativeError)
  }

  let metadata: Pick<UpdatesApi, 'createdAt' | 'manifest'> | undefined
  function readMetadata() {
    if (metadata) return metadata
    const running = readRunning()
    const createdAt = running?.createdAt
    const manifestJson = running?.manifestJson
    return (metadata = {
      createdAt: createdAt === undefined ? null : new Date(createdAt),
      manifest: manifestJson === undefined ? null : parseUpdateManifest(manifestJson),
    })
  }

  return Object.freeze({
    get isEnabled() {
      return readRunning()?.isEnabled ?? false
    },
    get runtimeVersion() {
      return readRunning()?.runtimeVersion ?? null
    },
    get updateId() {
      return readRunning()?.updateId ?? null
    },
    get isEmbeddedLaunch() {
      return readRunning()?.isEmbeddedLaunch ?? false
    },
    get createdAt() {
      return readMetadata().createdAt
    },
    get manifest() {
      return readMetadata().manifest
    },
    check,
    fetch,
    getStaged,
    addStagedListener,
    reload,
  })
}
