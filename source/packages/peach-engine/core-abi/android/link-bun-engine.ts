import { execFileSync } from 'node:child_process'
import {
  mkdirSync,
  mkdtempSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { dirname, join, resolve } from 'node:path'

// the link command is the last line of `scripts/build.ts <build flags> --trimmable=on -t commands bun-profile`,
// saved in the Bun build directory it runs from
const [linkCommand, library] = process.argv.slice(2)
if (!linkCommand || !library || process.argv.length !== 4)
  throw new Error(
    'usage: link-bun-engine.ts <Bun build directory>/bun-profile.link <libbun.so>',
  )

const command = readFileSync(linkCommand, 'utf8').trim().split('\n').at(-1) ?? ''
const trim = / (\S+\/scripts\/build\/trim\/link\.ts) bun-profile\.trim-work (\S+) /.exec(
  command,
)
const bunScript = / -Wl,--version-script=(\S+) /.exec(command)?.[1]
if (
  !/ --target=(x86_64|aarch64)-[\w-]*linux-android\d+ /.test(command) ||
  !command.includes(' -pie ') ||
  !command.endsWith(' -o bun-profile') ||
  !trim ||
  !bunScript
)
  throw new Error('expected the trimmable Android Bun executable link command')
const features = trim[2]!
const directory = dirname(resolve(linkCommand))

const output = resolve(library)
mkdirSync(dirname(output), { recursive: true })
const staging = mkdtempSync(join(dirname(output), '.android-bun-'))
try {
  // the embedding host's calls join the globals of Bun's own version script, whose `local: *`
  // would hide them, so the trim analysis reads the same exports the library keeps
  const embedded = readFileSync(join(import.meta.dirname, 'bun-engine.exports'), 'utf8')
    .split('\n')
    .filter((line) => line && !line.startsWith('#'))
  const versionScript = join(staging, 'version-script.lds')
  writeFileSync(
    versionScript,
    readFileSync(resolve(directory, bunScript), 'utf8').replace(
      'global:',
      `global:\n${embedded.map((pattern) => `\t${pattern};`).join('\n')}`,
    ),
  )
  // a library keeps only what its exports reach, so a feature may already be smaller than the
  // floor an executable's removal must clear
  const table = JSON.parse(readFileSync(features, 'utf8'))
  for (const feature of table.features) feature.minimumBytes = {}
  const libraryFeatures = join(staging, 'removable-features.json')
  writeFileSync(libraryFeatures, JSON.stringify(table))
  const pending = join(staging, 'libbun.so')
  const shared = command
    .replace(' bun-profile.trim-work ', ` ${join(staging, 'trim-work')} `)
    .replace(` ${features} `, ` ${libraryFeatures} `)
    .replace(' -pie ', ' -shared ')
    // -Bsymbolic keeps the LTO WebKit's emulated thread-local variables local
    .replace(' -Wl,-Bsymbolic-functions ', ' -Wl,-Bsymbolic ')
    .replace(/ -Wl,-Map=\S+/, ` -Wl,-Map=${join(staging, 'libbun.map')}`)
    .replace(
      ` -Wl,--version-script=${bunScript} `,
      ` -Wl,--version-script=${versionScript} `,
    )
    // a library without an entry has entry address 0, which the trim analysis reads as a root
    .replace(
      / -o bun-profile$/,
      ` -Wl,-u,bun_embed_create,-u,bun_embed_run_entry,-u,bun_embed_tick,-u,bun_embed_next_timeout,-u,bun_embed_poll_fd -Wl,-e,bun_embed_create -Wl,-soname,libbun.so,-z,max-page-size=16384 -o ${pending}`,
    )
  execFileSync('sh', ['-c', `exec ${shared}`], {
    cwd: directory,
    stdio: 'inherit',
    windowsHide: true,
  })
  renameSync(pending, output)
} finally {
  rmSync(staging, { recursive: true, force: true })
}
