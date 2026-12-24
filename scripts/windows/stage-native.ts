import { mkdir } from 'node:fs/promises'
import { join, resolve } from 'node:path'
import { packWindowsRuntime } from '../../source/scripts/ops/one-v3-release/pack-native'

// the released build support with this build's Windows runtime beside it, as ONE_NATIVE_ORIGIN serves it
const [output, runtime] = process.argv.slice(2)
if (!output || !runtime) throw new Error('usage: stage-native.ts <output> <windows runtime>')
const store = resolve(output)
await mkdir(join(store, 'pins'), { recursive: true })
await mkdir(join(store, 'archives'))
const { sourceCommit } = await Bun.file(
  join(import.meta.dir, '../../packages/one/native-release.json'),
).json()
const origin = 'https://r2.peachsim.com/one-native'
const read = async (path: string) => {
  const response = await fetch(`${origin}/${path}`)
  if (!response.ok) throw new Error(`${origin}/${path} answered ${response.status}`)
  return response
}
const pin = await (await read(`pins/${sourceCommit}.json`)).json()
const compiler = pin.artifacts.find((item: { name: string }) =>
  item.name.startsWith('one-native-compiler-'),
)
const packed = await packWindowsRuntime(join(store, 'packed'), resolve(runtime))
const bytes = await Bun.file(packed).bytes()
const sha256 = new Bun.CryptoHasher('sha256').update(bytes).digest('hex')
await Bun.write(join(store, 'archives', sha256 + '.tgz'), bytes)
await Bun.write(
  join(store, 'archives', compiler.sha256 + '.tgz'),
  await read(`archives/${compiler.sha256}.tgz`),
)
pin.artifacts = [
  compiler,
  { name: 'one-runtime-windows-x64-0.0.0.tgz', size: bytes.length, sha256 },
]
await Bun.write(join(store, 'pins', sourceCommit + '.json'), JSON.stringify(pin))
console.log(`Windows runtime archive: ${bytes.length} bytes ${sha256}`)
