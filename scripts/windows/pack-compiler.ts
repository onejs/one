import { mkdir } from 'node:fs/promises'
import { resolve } from 'node:path'
import { iosSdkFrameworks } from '../../source/packages/peach-engine/core-abi/build/one-sdk'
import { enterOneBun } from '../../source/scripts/ops/one-v3-release/host-bun'
import { packNativeToolchain } from '../../source/scripts/ops/one-v3-release/pack-native'

await enterOneBun()
const output = resolve(process.argv[2]!)
await mkdir(output, { recursive: true })
console.log(await packNativeToolchain(output, iosSdkFrameworks))
