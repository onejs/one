import { mkdir } from 'node:fs/promises'
import { basename, join, resolve } from 'node:path'
import { packWindowsRuntime } from '../../source/scripts/ops/one-v3-release/pack-native'

// this build's compiler and Windows runtime under the released pin, as ONE_NATIVE_ORIGIN serves them
const [output, runtime, compiler] = process.argv.slice(2)
if (!output || !runtime || !compiler)
  throw new Error('usage: stage-native.ts <output> <windows runtime> <compiler.tgz>')
const store = resolve(output)
await mkdir(join(store, 'pins'), { recursive: true })
const { sourceCommit } = await Bun.file(
  join(import.meta.dir, '../../packages/one/native-release.json'),
).json()
const packed = [
  resolve(compiler),
  await packWindowsRuntime(join(store, 'packed'), resolve(runtime)),
]
const artifacts = await Promise.all(
  packed.map(async (path) => {
    const bytes = await Bun.file(path).bytes()
    const sha256 = new Bun.CryptoHasher('sha256').update(bytes).digest('hex')
    await Bun.write(join(store, 'archives', sha256 + '.tgz'), bytes)
    return { name: basename(path), size: bytes.length, sha256 }
  }),
)
await Bun.write(
  join(store, 'pins', sourceCommit + '.json'),
  JSON.stringify({ format: 1, sourceCommit, artifacts, runtimes: [] }),
)
console.log(artifacts)
