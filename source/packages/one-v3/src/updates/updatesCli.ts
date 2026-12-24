import { publishUpdate } from './publishUpdate'
import { parseUpdatesPublish } from './updatesOptions'

export async function runUpdatesPublish(args: string[], dependencyRoot?: string) {
  const options = parseUpdatesPublish(args)
  const manifest = await publishUpdate({ ...options, dependencyRoot })
  console.log(
    `published ${manifest.id} for ${options.target === 'android' ? 'Android' : 'iOS'} runtime ${manifest.runtimeVersion}; source maps in ${manifest.sourceMaps}`,
  )
  return manifest
}
