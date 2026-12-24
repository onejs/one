import { copyFile, mkdir } from 'node:fs/promises'
import { basename, join, resolve } from 'node:path'
import { packWindowsRuntime } from '../../source/scripts/ops/one-v3-release/pack-native'
import { readManifest } from '../release'

// the Windows runtime and a compiler under this commit's Windows pin, as ONE_NATIVE_ORIGIN
// serves them. with no compiler named it takes the one this version released
const [output, runtime, compiler] = process.argv.slice(2)
if (!output || !runtime)
  throw new Error('usage: stage-native.ts <output> <windows runtime> [compiler.tgz]')
const store = resolve(output)
await mkdir(join(store, 'archives'), { recursive: true })
await mkdir(join(store, 'pins'), { recursive: true })
const { origin, pin } = await readManifest(resolve(import.meta.dir, '../..'))

async function keep(path: string) {
  const bytes = await Bun.file(path).bytes()
  const sha256 = new Bun.CryptoHasher('sha256').update(bytes).digest('hex')
  await copyFile(path, join(store, 'archives', sha256 + '.tgz'))
  return { name: basename(path), size: bytes.length, sha256 }
}
async function released() {
  const archive = pin.artifacts.find(({ name }) => name.startsWith('one-native-compiler-'))
  if (!archive) throw new Error('The release pins no compiler')
  const path = join(store, archive.name)
  await Bun.write(path, await fetch(`${origin}/one-native/archives/${archive.sha256}.tgz`))
  const stored = await keep(path)
  if (stored.sha256 !== archive.sha256) throw new Error('The released compiler changed')
  return pin.artifacts
}
const artifacts = [
  ...(compiler ? [await keep(resolve(compiler))] : await released()),
  await keep(await packWindowsRuntime(join(store, 'packed'), resolve(runtime))),
]
await Bun.write(
  join(store, 'pins', pin.sourceCommit + '-windows-x64.json'),
  JSON.stringify({ ...pin, artifacts }),
)
console.log(artifacts)
