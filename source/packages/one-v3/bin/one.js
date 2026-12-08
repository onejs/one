#!/usr/bin/env bun
import { runOne } from '@one/native-engine/web-cli'
import { enterOneBun } from '../../../scripts/ops/one-v3-release/host-bun'

await enterOneBun()

await runOne(process.argv.slice(2), undefined, async (args) => {
  const { runUpdatesPublish } = await import('../src/updates/updatesCli')
  await runUpdatesPublish(args)
})
