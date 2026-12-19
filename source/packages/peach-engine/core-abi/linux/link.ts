import { execFileSync, spawn } from 'node:child_process'
import { mkdirSync, readdirSync } from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import {
  cppChecks,
  parseSanitize,
  sanitizerCompileFlags,
  sanitizerLinkFlags,
  type SanitizerMode,
} from '../build/cpp-checks'
import { builderHome } from '../closure/nativeSkia'
import { createObjectCompiler } from '../closure/objectCompiler'

type LinuxHostLink = {
  output: string
  coreArchive: string
  skia: string
  libraries: string
  headers: string
  compiler: string
  sanitize?: SanitizerMode | null
  // a shipped runtime keeps no symbol table
  strip?: boolean
}

function run(command: string, args: string[]) {
  execFileSync(command, args, { stdio: 'inherit', windowsHide: true })
}

async function runAsync(command: string, args: string[]) {
  const child = spawn(command, args, { stdio: 'inherit', windowsHide: true })
  const status = await new Promise<number | null>((resolveExit, reject) => {
    child.on('error', reject)
    child.on('close', resolveExit)
  })
  if (status !== 0) throw new Error(`${command} exited with status ${status ?? 'null'}`)
}

function pkgConfig(...args: string[]) {
  return execFileSync('pkg-config', args, { encoding: 'utf8', windowsHide: true }).trim()
}

export async function linkLinuxHost({
  output,
  coreArchive,
  skia,
  libraries,
  headers,
  compiler,
  sanitize = null,
  strip = false,
}: LinuxHostLink) {
  const here = import.meta.dirname
  const repo = resolve(here, '../../../..')
  const objDir = join(output, 'obj')
  mkdirSync(objDir, { recursive: true })
  const markdown = join(here, '../markdown')
  const markdownBuild = join(output, 'markdown')
  const dawn = [
    join(skia, 'third_party/externals/dawn/include'),
    join(libraries, 'gen/third_party/dawn/include'),
  ]
  const dependencies = [
    'gtk4 >= 4.12',
    'pangocairo',
    'libadwaita-1 >= 1.4',
    'wayland-client',
    'fontconfig',
    'gstreamer-app-1.0',
    'vte-2.91-gtk4',
    'libsecret-1',
    'girepository-2.0',
  ]

  const protocol = join(
    pkgConfig('--variable=pkgdatadir', 'wayland-protocols'),
    'stable/viewporter/viewporter.xml',
  )
  const protocolSource = join(output, 'viewporter-protocol.c')
  const protocolObject = join(output, 'viewporter-protocol.o')
  run('wayland-scanner', [
    'client-header',
    protocol,
    join(output, 'viewporter-client-protocol.h'),
  ])
  run('wayland-scanner', ['private-code', protocol, protocolSource])
  const archives = readdirSync(libraries)
    .filter(
      (name) =>
        /^lib.*\.a$/.test(name) &&
        !/allocator|raw_ptr|skottie|sksg|skresources|skparagraph/.test(name),
    )
    .map((file) => join(libraries, file))
  const pathops = join(libraries, 'obj/src/pathops')
  const objects = readdirSync(pathops)
    .filter((file) => file.endsWith('.o'))
    .map((file) => join(pathops, file))
  const checks = [
    ...cppChecks(Boolean(sanitize), compiler.includes('clang') ? 'clang' : 'gcc'),
    ...sanitizerCompileFlags(sanitize),
    '-D_GLIBCXX_ASSERTIONS',
  ]
  const compileFlags = [
    '-std=c++20',
    ...checks,
    sanitize ? '-O1' : '-O2',
    '-fPIC',
    '-fvisibility=hidden',
    `-ffile-prefix-map=${repo}=/src/contrast`,
    `-ffile-prefix-map=${builderHome}=/build`,
    '-I' + headers,
    ...[output, dirname(coreArchive), join(here, '..'), ...dawn].map(
      (path) => '-I' + path,
    ),
    ...pkgConfig('--cflags', ...dependencies, 'webkitgtk-6.0')
      .split(/\s+/)
      .filter(Boolean),
  ]
  const hostSources = [
    ...[
      'Accessibility.cpp',
      'Bridge.cpp',
      'Desktop.cpp',
      'Controls.cpp',
      'PeachGI.cpp',
      'Presentation.cpp',
      'WaylandTarget.cpp',
    ].map((file) => join(here, file)),
    join(markdown, 'host-markdown.cpp'),
  ]
  const hostObjects = hostSources.map((source) => join(objDir, `${basename(source)}.o`))
  const compileObject = createObjectCompiler({
    output,
    repo,
    compiler,
    version: execFileSync(compiler, ['--version'], {
      encoding: 'utf8',
      windowsHide: true,
    }).trim(),
    mode: 'linux-host',
    portablePrefixes: [
      [skia, '<skia>'],
      [libraries, '<libs>'],
      [headers, '<node>'],
      [dirname(coreArchive), '<core>'],
      [builderHome, '<builders>'],
    ],
    run: runAsync,
  })
  await Promise.all([
    runAsync(process.execPath, [
      join(markdown, 'build.ts'),
      'native',
      markdownBuild,
      compiler,
    ]),
    runAsync(compiler, ['-fPIC', '-x', 'c', '-c', protocolSource, '-o', protocolObject]),
    ...hostSources.map((source, index) =>
      compileObject(source, hostObjects[index]!, compileFlags, []),
    ),
  ])
  run(compiler, [
    ...sanitizerLinkFlags(sanitize),
    '-shared',
    ...hostObjects,
    protocolObject,
    '-Wl,--start-group',
    coreArchive,
    join(markdownBuild, 'libpeachmarkdown.a'),
    ...archives,
    ...objects,
    '-Wl,--end-group',
    '-Wl,--gc-sections',
    '-Wl,--exclude-libs,ALL',
    '-Wl,-rpath,$ORIGIN',
    ...(strip ? ['-Wl,--strip-all'] : []),
    ...pkgConfig('--libs', ...dependencies)
      .split(/\s+/)
      .filter(Boolean),
    '-ldl',
    '-pthread',
    '-o',
    join(output, 'peach-linux.node'),
  ])
}

if (import.meta.main) {
  const { values } = parseArgs({
    options: {
      out: { type: 'string' },
      core: { type: 'string' },
      skia: { type: 'string' },
      libraries: { type: 'string' },
      'node-api-headers': { type: 'string' },
      compiler: { type: 'string', default: 'clang++' },
      sanitize: { type: 'string' },
    },
  })
  const { out, core, skia, libraries, compiler } = values
  const sanitize = parseSanitize(values.sanitize ?? process.env.PEACH_SANITIZE)
  const headers = values['node-api-headers']
  if (!out || !core || !skia || !libraries || !headers)
    throw new Error(
      'usage: link.ts --out <dir> --core <archive> --skia <dir> --libraries <dir> --node-api-headers <dir> [--compiler c++] [--sanitize asan,ubsan|tsan]',
    )
  await linkLinuxHost({
    output: resolve(out),
    coreArchive: resolve(core),
    skia: resolve(skia),
    libraries: resolve(libraries),
    headers: resolve(headers),
    compiler,
    sanitize,
  })
}
