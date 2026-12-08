import { execFileSync } from 'node:child_process'
import {
  mkdirSync,
  mkdtempSync,
  readdirSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { delimiter, dirname, join } from 'node:path'
import { unpackAndroidArchives } from './archive-inputs'

// compiles the Java host once into a class jar that each app's packager dexes. the
// library resource classes are generated without final ids so the host reads the ids
// each app's own resource link assigns. PeachAppNativeSources stays per app.
export function compileAndroidHostClasses({
  sources,
  stub,
  jars,
  archives,
  api,
  tools,
  output,
}: {
  sources: readonly string[]
  stub: string
  jars: readonly string[]
  archives: readonly string[]
  api: string
  tools: string
  output: string
}) {
  mkdirSync(dirname(output), { recursive: true })
  const staging = mkdtempSync(join(dirname(output), '.host-classes-'))
  const run = (tool: string, args: string[]) =>
    execFileSync(tool, args, { stdio: 'inherit' })
  try {
    const unpacked = unpackAndroidArchives([...archives], staging)
    const aapt2 = join(tools, 'aapt2')
    const resources = unpacked.flatMap((archive, index) => {
      if (!archive.resources) return []
      const compiled = join(staging, `resources-${index}.zip`)
      run(aapt2, ['compile', '--dir', archive.resources, '-o', compiled])
      return [compiled]
    })
    const manifest = join(staging, 'AndroidManifest.xml')
    writeFileSync(manifest, '<manifest package="dev.peach.runtime.symbols" />\n')
    const symbols = join(staging, 'symbols')
    run(aapt2, [
      'link',
      '-o',
      join(staging, 'symbols.apk'),
      '--manifest',
      manifest,
      '-I',
      api,
      '--java',
      symbols,
      '--non-final-ids',
      '--extra-packages',
      [...new Set(unpacked.map((archive) => archive.name))].join(':'),
      '--auto-add-overlay',
      ...resources.flatMap((file) => ['-R', file]),
    ])
    const stubSource = join(staging, 'PeachAppNativeSources.java')
    writeFileSync(stubSource, stub)
    const classes = join(staging, 'classes')
    run('javac', [
      // the sources are UTF-8 whatever the host locale
      '-encoding',
      'UTF-8',
      '--release',
      '8',
      '-classpath',
      [api, ...jars, ...unpacked.flatMap((archive) => archive.jars)].join(delimiter),
      '-d',
      classes,
      ...sources,
      stubSource,
      ...readdirSync(symbols, { recursive: true, encoding: 'utf8' })
        .filter((file) => file.endsWith('.java'))
        .map((file) => join(symbols, file)),
    ])
    const host = join(classes, 'dev/peach/core')
    const entries = readdirSync(host)
      .filter((file) => file.endsWith('.class') && !/^PeachAppNativeSources\b/.test(file))
      .sort()
    const pending = join(staging, 'host.jar')
    run('jar', [
      '--create',
      '--no-manifest',
      '--file',
      pending,
      ...entries.flatMap((file) => ['-C', classes, join('dev/peach/core', file)]),
    ])
    renameSync(pending, output)
    return output
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
}
