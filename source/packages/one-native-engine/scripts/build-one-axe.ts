// builds the archive `one test --target ios` downloads for input: a universal release
// build of One's AXe with idb's frameworks beside it. prints the archive's sha256,
// which iosInput.ts pins; the archive is written as <output>/<sha256>.tgz
// usage: bun build-one-axe.ts <output directory> [idb frameworks directory]
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { cpSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { axeFrameworks, prepareOneAxeSource } from '../src/testNative/oneAxe'

const [outputArgument, frameworksArgument] = process.argv.slice(2)
if (!outputArgument)
  throw new Error('usage: build-one-axe.ts <output directory> [idb frameworks directory]')
const output = resolve(outputArgument)
// Homebrew's xcodebuildmcp bundles the idb frameworks AXe releases link
const frameworks =
  frameworksArgument ??
  join(
    execFileSync('brew', ['--prefix', 'xcodebuildmcp'], { encoding: 'utf8' }).trim(),
    'libexec/bundled/Frameworks',
  )
const rpaths = (binary: string) =>
  execFileSync('otool', ['-l', binary], { encoding: 'utf8' })
    .split('\n')
    .flatMap((line) => line.match(/^\s+path (\S+) \(offset/)?.[1] ?? [])

const work = mkdtempSync(join(tmpdir(), 'one-axe-'))
try {
  const { source, headers } = await prepareOneAxeSource(work, frameworks)
  const build = ['build', '--package-path', source, '-c', 'release', '--product', 'axe']
  const architectures = ['--arch', 'arm64', '--arch', 'x86_64']
  const env = { ...process.env, IDB_CHECKOUT_DIR: headers }
  execFileSync('swift', [...build, ...architectures], { env, stdio: 'inherit' })
  const products = execFileSync(
    'swift',
    [...build, ...architectures, '--show-bin-path'],
    {
      env,
      encoding: 'utf8',
    },
  ).trim()
  const stage = join(work, 'one-axe')
  const axe = join(stage, 'axe')
  mkdirSync(join(stage, 'Frameworks'), { recursive: true })
  cpSync(join(products, 'axe'), axe)
  for (const name of axeFrameworks) {
    const framework = join(stage, 'Frameworks', `${name}.framework`)
    cpSync(join(frameworks, `${name}.framework`), framework, {
      recursive: true,
      verbatimSymlinks: true,
    })
    // Homebrew gives each framework an absolute install name; the archive's sit beside axe
    const library = join(framework, 'Versions/A', name)
    const installed = execFileSync('otool', ['-D', library], { encoding: 'utf8' })
      .trim()
      .split('\n')
      .at(-1)!
    const relative = `@rpath/${name}.framework/Versions/A/${name}`
    execFileSync('install_name_tool', ['-id', relative, library])
    execFileSync('install_name_tool', ['-change', installed, relative, axe])
  }
  for (const path of new Set(rpaths(axe)))
    if (path.startsWith('/') && path !== '/usr/lib/swift')
      execFileSync('install_name_tool', ['-delete_rpath', path, axe])
  if (!rpaths(axe).includes('@executable_path/Frameworks'))
    execFileSync('install_name_tool', ['-add_rpath', '@executable_path/Frameworks', axe])
  for (const name of axeFrameworks)
    execFileSync('codesign', [
      '--force',
      '--sign',
      '-',
      join(stage, 'Frameworks', `${name}.framework`),
    ])
  execFileSync('codesign', ['--force', '--sign', '-', axe])
  execFileSync(axe, ['one-test-input', '--help'], { stdio: 'ignore' })
  const archive = join(work, 'one-axe.tgz')
  execFileSync('tar', ['-czf', archive, '-C', stage, 'axe', 'Frameworks'], {
    env: { ...process.env, COPYFILE_DISABLE: '1' },
  })
  const sha256 = createHash('sha256').update(readFileSync(archive)).digest('hex')
  mkdirSync(output, { recursive: true })
  cpSync(archive, join(output, `${sha256}.tgz`))
  console.log(sha256)
} finally {
  rmSync(work, { recursive: true, force: true })
}
