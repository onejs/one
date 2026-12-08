import { publishIOSUpdate } from './publishIosUpdate'
import { parseUpdatesPublish } from './updatesOptions'

export async function runUpdatesPublish(args: string[], dependencyRoot?: string) {
  const manifest = await publishIOSUpdate({
    ...parseUpdatesPublish(args),
    dependencyRoot,
  })
  console.log(`published ${manifest.id} for iOS runtime ${manifest.runtimeVersion}`)
  return manifest
}
