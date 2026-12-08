import { execFileSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { readManifest } from './release'

// packages/one is the built package exactly as it publishes, and release/manifest.json
// describes the release it belongs to
const repo = resolve(import.meta.dir, '..')
const root = join(repo, 'packages/one')
const pkg = await Bun.file(join(root, 'package.json')).json()
const manifest = await readManifest(repo)
const failures: string[] = []
if (pkg.name !== 'one') failures.push(`packages/one is named ${pkg.name}`)
if (pkg.private) failures.push('packages/one is private')
if (pkg.license !== 'MIT')
  failures.push(`packages/one is licensed ${pkg.license}, not MIT`)
if (pkg.version !== manifest.version)
  failures.push(`packages/one is ${pkg.version}, the release is ${manifest.version}`)
const { sourceCommit } = await Bun.file(join(root, 'native-release.json')).json()
if (sourceCommit !== manifest.pin.sourceCommit)
  failures.push(
    `packages/one pins ${sourceCommit}, the release pins ${manifest.pin.sourceCommit}`,
  )

const targets = (value: unknown): string[] =>
  typeof value === 'string'
    ? [value]
    : value && typeof value === 'object'
      ? Object.values(value).flatMap(targets)
      : []
// npm publish silently drops a bin written as ./path
for (const path of targets(pkg.bin))
  if (path.startsWith('./'))
    failures.push(`npm drops the bin ${path}; write it without ./`)
for (const path of [...targets(pkg.exports), ...targets(pkg.bin), ...pkg.files])
  if (!path.includes('*') && !existsSync(join(root, path)))
    failures.push(`packages/one is missing ${path}`)
const packResult = JSON.parse(
  execFileSync('npm', ['pack', '--dry-run', '--json', '--ignore-scripts'], {
    cwd: root,
    encoding: 'utf8',
    maxBuffer: 64 * 1024 * 1024,
  }),
)
const packed = Array.isArray(packResult) ? packResult[0] : packResult
const files: string[] = packed.files.map((file: { path: string }) => file.path)
for (const file of files) if (file.endsWith('.map')) failures.push(`packs ${file}`)
for (const peer of ['react', 'react-dom', 'scheduler'])
  if (!files.includes(`dist-lib/node_modules/${peer}/package.json`))
    failures.push(`does not pack its bundled ${peer}`)

if (failures.length) {
  console.error(failures.join('\n'))
  process.exit(1)
}
console.log(`one@${pkg.version}: ${files.length} files pack, pinned to ${sourceCommit}`)
