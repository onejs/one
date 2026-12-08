export interface OneUpdatesAsset {
  hash: string
  url: string
  path: string
}

export type OneUpdatesMetadataValue = string | number | boolean

export interface OneUpdatesManifest {
  id: string
  createdAt: string
  runtimeVersion: string
  launchAsset: OneUpdatesAsset
  assets: OneUpdatesAsset[]
  // only the changed modules, for the iOS binary whose module contract has this hash
  modules?: { contract: string; asset: OneUpdatesAsset }
  metadata: Record<string, OneUpdatesMetadataValue>
}

export interface OneUpdatesStoredUpdate {
  id: string
  createdAt: string
  runtimeVersion: string
  successes: number
  failed: boolean
  manifestJson: string
  filePrefix: string
}

export interface OneUpdatesStoredState {
  updates: Record<string, OneUpdatesStoredUpdate>
  launching: string | null
}

export interface OneUpdatesLaunchContext {
  enabled: boolean
  runtimeVersion: string | undefined
  updateId: string
  isEmbeddedLaunch: boolean
  createdAt: string
  manifestJson: string | undefined
  assetPaths: ReadonlySet<string>
  reportFirstRouteRendered?: () => void
}

export interface OneUpdatesAssetBridge {
  resolveAssetUri(path: string): string | null
  readAsset(uri: string): Promise<Uint8Array>
}

declare global {
  // eslint-disable-next-line no-var
  var __peachOneUpdatesLaunchContext: OneUpdatesLaunchContext | undefined
  // eslint-disable-next-line no-var
  var __peachOneUpdatesAssetBridge: OneUpdatesAssetBridge | undefined
}

export type OneUpdatesCheckResult =
  | { type: 'available'; manifestJson: string }
  | { type: 'none' }

export type OneUpdatesFetchResult =
  | { type: 'fetched'; manifestJson: string }
  | { type: 'none' }
