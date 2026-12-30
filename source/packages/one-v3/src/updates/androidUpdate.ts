import { callAndroidService, callAndroidServiceSync } from '../platform/androidService'
import { oneError } from '../platform/errors'
import type { OneErrorCode } from '../platform/errorCodes'
import type { AndroidUpdatesDriver } from '../platform/updates/nativeUpdates'
import type { OneUpdatesManifest } from './contract'

// the binary's update configuration, written beside the compiled program by
// one build when native.app.updates and ONE_UPDATES_PUBLIC_KEY are set
interface Config {
  url: string
  runtimeVersion: string
  publicKey: string
  applicationId: string
  embeddedId: string
  embeddedCreatedAt: string
}

interface Record {
  manifest: string
  signature: string
  proven: boolean
}

interface State {
  records: { [id: string]: Record }
  failed: { [id: string]: string }
  launching: string | null
}

interface Manifest extends OneUpdatesManifest {
  applicationId: string
  format: string
}

const format = 'one-android-source-v1'
const contentHash = /^[A-Za-z0-9_-]{43}$/
const uuid = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/

function files<T>(method: string, args: object): T {
  return callAndroidServiceSync('FileSystem', method, args)
}

function readText(uri: string) {
  try {
    return files<string>('readText', { uri })
  } catch {
    return undefined
  }
}

function writeText(uri: string, data: string) {
  const pending = uri + '.pending'
  files('writeData', { uri: pending, data })
  files('move', { uri: pending, destination: uri, overwrite: true })
}

function remove(uri: string) {
  if (files<{ exists: boolean }>('getInfo', { uri }).exists) files('delete', { uri })
}

const hash = (bytes: Uint8Array | string) =>
  new Bun.CryptoHasher('sha256').update(bytes).digest('base64url')

function updatesError(code: OneErrorCode, message: string) {
  return oneError(code, `${code}: ${message}`)
}

function readConfig(): Config | undefined {
  const text = readText('asset:///one-updates.json')
  return text === undefined ? undefined : JSON.parse(text)
}

function createAndroidUpdates(config: Config) {
  const { applicationSupport } = files<{ applicationSupport: string }>(
    'getDirectories',
    {},
  )
  const directory = applicationSupport + 'one-v3-updates/'
  const stateUri = directory + 'state.json'
  const publicKey = crypto.subtle.importKey(
    'raw',
    Buffer.from(config.publicKey, 'base64'),
    { name: 'Ed25519' },
    false,
    ['verify'],
  )
  // manifests whose signatures verified, by update id
  const trusted = new Map<string, Manifest>()
  const embeddedDate = Date.parse(config.embeddedCreatedAt)
  const base = `${config.url.replace(/\/+$/, '')}/android/${config.runtimeVersion}/`
  const listeners = new Set<(stagedJson: string | undefined) => void>()
  let state: State = { records: {}, failed: {}, launching: null }
  let running: Manifest | undefined
  let runningJson: string | undefined
  let pending: Promise<{ type: 'fetched' | 'none'; manifestJson?: string }> | undefined

  const bundleUri = (id: string) => directory + id + '.js'

  function save(next: State) {
    files('makeDirectory', { uri: directory, intermediates: true })
    writeText(stateUri, JSON.stringify(next))
    state = next
  }

  function isManifest(manifest: unknown): manifest is Manifest {
    return (
      typeof manifest === 'object' &&
      manifest !== null &&
      'format' in manifest &&
      manifest.format === format &&
      'applicationId' in manifest &&
      manifest.applicationId === config.applicationId &&
      'id' in manifest &&
      typeof manifest.id === 'string' &&
      uuid.test(manifest.id) &&
      'createdAt' in manifest &&
      typeof manifest.createdAt === 'string' &&
      !Number.isNaN(Date.parse(manifest.createdAt)) &&
      'runtimeVersion' in manifest &&
      typeof manifest.runtimeVersion === 'string' &&
      'launchAsset' in manifest &&
      typeof manifest.launchAsset === 'object' &&
      manifest.launchAsset !== null &&
      'path' in manifest.launchAsset &&
      manifest.launchAsset.path === 'app.js' &&
      'hash' in manifest.launchAsset &&
      typeof manifest.launchAsset.hash === 'string' &&
      contentHash.test(manifest.launchAsset.hash) &&
      'url' in manifest.launchAsset &&
      manifest.launchAsset.url === `assets/${manifest.launchAsset.hash}.js` &&
      'assets' in manifest &&
      Array.isArray(manifest.assets) &&
      manifest.assets.length === 0 &&
      'metadata' in manifest &&
      typeof manifest.metadata === 'object' &&
      manifest.metadata !== null
    )
  }

  // a signed manifest is the publisher's JSON
  async function verified(record: Record) {
    const signed = await crypto.subtle.verify(
      'Ed25519',
      await publicKey,
      Buffer.from(record.signature, 'base64'),
      Buffer.from(record.manifest),
    )
    const manifest: unknown = signed ? JSON.parse(record.manifest) : undefined
    return isManifest(manifest) ? manifest : undefined
  }

  // the updates this binary may run, newest first
  function candidates() {
    return Object.keys(state.records)
      .flatMap((id) => {
        const manifest = state.failed[id] === undefined ? trusted.get(id) : undefined
        const date = manifest ? Date.parse(manifest.createdAt) : 0
        return manifest &&
          manifest.id === id &&
          manifest.runtimeVersion === config.runtimeVersion &&
          date > embeddedDate
          ? [{ manifest, date }]
          : []
      })
      .sort((a, b) =>
        a.date === b.date ? (a.manifest.id < b.manifest.id ? 1 : -1) : b.date - a.date,
      )
  }

  function source(manifest: Manifest) {
    const text = readText(bundleUri(manifest.id))
    return text !== undefined &&
      !text.includes('\0') &&
      hash(text) === manifest.launchAsset.hash
      ? text
      : undefined
  }

  const selectedDate = () => (running ? Date.parse(running.createdAt) : embeddedDate)

  // keeps the running update, the newest staged one and one proven fallback
  function reap() {
    const keep = new Set<string>()
    if (running) keep.add(running.id)
    const current = selectedDate()
    let staged = false
    let previous = false
    for (const { manifest, date } of candidates()) {
      if (date > current && !staged) {
        staged = true
        keep.add(manifest.id)
      }
      if (
        (!running || date < current) &&
        state.records[manifest.id]?.proven &&
        !previous
      ) {
        previous = true
        keep.add(manifest.id)
      }
    }
    const removed = Object.keys(state.records).filter((id) => !keep.has(id))
    if (!removed.length) return
    for (const id of removed) trusted.delete(id)
    save({
      ...state,
      records: Object.fromEntries(
        Object.entries(state.records).filter(([id]) => keep.has(id)),
      ),
    })
    for (const id of removed) remove(bundleUri(id))
  }

  // picks the newest update that verifies; an update still on trial from the
  // previous launch never proved itself, so it is marked failed first
  async function sourceForLaunch() {
    const saved = readText(stateUri)
    if (saved !== undefined) state = JSON.parse(saved)
    for (const [id, record] of Object.entries(state.records)) {
      const manifest = await verified(record)
      if (manifest) trusted.set(id, manifest)
    }
    const next: State = {
      ...state,
      failed: Object.fromEntries(
        Object.entries(state.failed).filter(
          ([, date]) => Date.parse(date) > embeddedDate,
        ),
      ),
      launching: null,
    }
    const trial = state.launching && state.records[state.launching]
    const tried =
      trial && !trial.proven && state.launching ? trusted.get(state.launching) : undefined
    if (state.launching && tried) next.failed[state.launching] = tried.createdAt
    if (state.launching) save(next)
    for (const { manifest } of candidates()) {
      const record = state.records[manifest.id]
      const text = source(manifest)
      if (text === undefined) {
        next.failed[manifest.id] = manifest.createdAt
        continue
      }
      if (!record.proven) next.launching = manifest.id
      save(next)
      running = manifest
      runningJson = record.manifest
      if (record.proven) reap()
      return text
    }
    if (Object.keys(next.records).length) save(next)
    reap()
    return undefined
  }

  function launchFailed() {
    if (!running) return
    save({
      ...state,
      failed: { ...state.failed, [running.id]: running.createdAt },
      launching: state.launching === running.id ? null : state.launching,
    })
    running = undefined
    runningJson = undefined
    reap()
  }

  async function download(url: string, limit: number, allowMissing = false) {
    const response = await fetch(url)
    if (response.status === 404 && allowMissing) return undefined
    if (response.status !== 200)
      throw new Error(`Update server returned HTTP ${response.status}.`)
    const bytes = new Uint8Array(await response.arrayBuffer())
    if (!bytes.length || bytes.length > limit)
      throw new Error('Invalid update source or content hash.')
    return bytes
  }

  async function available() {
    const bytes = await download(base + 'manifest.json', 256 * 1024, true)
    if (!bytes) return undefined
    const signature = await download(base + `assets/${hash(bytes)}.sig`, 64)
    if (!signature) return undefined
    const record: Record = {
      manifest: new TextDecoder('utf-8', { fatal: true }).decode(bytes),
      signature: Buffer.from(signature).toString('base64'),
      proven: false,
    }
    const manifest = await verified(record)
    if (!manifest) throw new Error('Invalid update manifest or signature.')
    const minimum = Math.max(embeddedDate, candidates()[0]?.date ?? embeddedDate)
    return manifest.runtimeVersion === config.runtimeVersion &&
      state.records[manifest.id] === undefined &&
      state.failed[manifest.id] === undefined &&
      Date.parse(manifest.createdAt) > minimum
      ? { manifest, record }
      : undefined
  }

  async function fetchUpdate() {
    const found = await available()
    if (!found) return { type: 'none' as const }
    const { manifest, record } = found
    const bytes = await download(base + manifest.launchAsset.url, 128 * 1024 * 1024)
    if (!bytes || hash(bytes) !== manifest.launchAsset.hash || bytes.includes(0))
      throw new Error('Invalid update source or content hash.')
    const text = new TextDecoder('utf-8', { fatal: true }).decode(bytes)
    files('makeDirectory', { uri: directory, intermediates: true })
    const staging = directory + crypto.randomUUID() + '.js'
    try {
      files('writeData', { uri: staging, data: text })
      files('move', {
        uri: staging,
        destination: bundleUri(manifest.id),
        overwrite: true,
      })
      save({ ...state, records: { ...state.records, [manifest.id]: record } })
      trusted.set(manifest.id, manifest)
    } catch (error) {
      remove(staging)
      remove(bundleUri(manifest.id))
      throw error
    }
    reap()
    for (const listener of [...listeners]) listener(record.manifest)
    return { type: 'fetched' as const, manifestJson: record.manifest }
  }

  const driver: AndroidUpdatesDriver = {
    isEnabled: true,
    runtimeVersion: config.runtimeVersion,
    get updateId() {
      return running?.id ?? config.embeddedId
    },
    get isEmbeddedLaunch() {
      return running === undefined
    },
    get createdAt() {
      return running?.createdAt ?? config.embeddedCreatedAt
    },
    get manifestJson() {
      return runningJson
    },
    async check() {
      try {
        const found = await available()
        return found
          ? { type: 'available', manifestJson: found.record.manifest }
          : { type: 'none' }
      } catch (error) {
        throw updatesError(
          'E_UPDATES_CHECK',
          error instanceof Error ? error.message : String(error),
        )
      }
    },
    fetch() {
      pending ??= fetchUpdate()
        .catch((error: unknown) => {
          throw updatesError(
            'E_UPDATES_FETCH',
            error instanceof Error ? error.message : String(error),
          )
        })
        .finally(() => {
          pending = undefined
        })
      return pending
    },
    getStagedJson() {
      const current = selectedDate()
      const staged = candidates().find(({ date }) => date > current)
      return staged && state.records[staged.manifest.id].manifest
    },
    addStagedListener(listener) {
      listeners.add(listener)
      return () => listeners.delete(listener)
    },
    // the update runs from the next process, so the app restarts
    async reload() {
      await callAndroidService('Updates', 'restart')
    },
    // the restarted app opens the version before an update that failed on trial
    startupFailed() {
      if (!running || state.launching !== running.id) return
      launchFailed()
      void callAndroidService('Updates', 'restart')
    },
    markLaunchSuccessful() {
      if (!running || state.launching !== running.id) return
      const record = state.records[running.id]
      save({
        ...state,
        records: {
          ...state.records,
          [running.id]: { ...record, proven: true },
        },
        launching: null,
      })
      reap()
    },
  }
  return { driver, sourceForLaunch, launchFailed }
}

// runs the compiled app, or the newest verified update's source in its place
export async function loadAndroidUpdate(loadCompiled: () => Promise<unknown>) {
  const config = readConfig()
  if (!config) return loadCompiled()
  const updates = createAndroidUpdates(config)
  globalThis.__oneAndroidUpdates = updates.driver
  let source: string | undefined
  try {
    source = await updates.sourceForLaunch()
  } catch (error) {
    console.error('One updates could not select an update', error)
  }
  if (source === undefined) return loadCompiled()
  try {
    ;(0, eval)(source)
  } catch (error) {
    console.error('One update could not start', error)
    updates.launchFailed()
    return loadCompiled()
  }
}
