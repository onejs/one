import { execFileSync } from 'node:child_process'
import { mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'

// the link command is the last line of `scripts/build.ts <build flags> -t commands bun-profile`,
// saved in the Bun build directory it runs from
const [linkCommand, library] = process.argv.slice(2)
if (!linkCommand || !library || process.argv.length !== 4)
  throw new Error(
    'usage: link-bun-engine.ts <Bun build directory>/bun-profile.link <libbun.so>',
  )

const command = readFileSync(linkCommand, 'utf8').trim().split('\n').at(-1) ?? ''
if (
  !/ --target=(x86_64|aarch64)-[\w-]*linux-android\d+ /.test(command) ||
  !command.includes(' -pie ') ||
  !command.endsWith(' -o bun-profile')
)
  throw new Error('expected the Android Bun executable link command')

const output = resolve(library)
mkdirSync(dirname(output), { recursive: true })
const staging = mkdtempSync(join(dirname(output), '.android-bun-'))
const pending = join(staging, 'libbun.so')
const exports = join(import.meta.dirname, 'bun-engine.exports')
const shared = command
  .replace(' -pie ', ' -shared ')
  .replace(' -Wl,-Bsymbolic-functions ', ' -Wl,-Bsymbolic ')
  .replace(/ -Wl,-Map=\S+/, '')
  .replace(/ -Wl,--export-dynamic-symbol-list=\S+/, '')
  .replace(/ -Wl,--version-script=\S+/, '')
  .replace(/ -o bun-profile$/, ' -o "$1"')
try {
  execFileSync(
    'sh',
    [
      '-c',
      `exec ${shared} "-Wl,--version-script=$2" -Wl,-u,bun_embed_create,-u,bun_embed_run_entry,-u,bun_embed_tick,-u,bun_embed_next_timeout,-u,bun_embed_poll_fd -Wl,-soname,libbun.so,-z,max-page-size=16384`,
      'link-bun-engine',
      pending,
      exports,
    ],
    { cwd: dirname(resolve(linkCommand)), stdio: 'inherit' },
  )
  renameSync(pending, output)
} finally {
  rmSync(staging, { recursive: true, force: true })
}
