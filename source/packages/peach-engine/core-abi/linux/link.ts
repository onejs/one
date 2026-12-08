import { execFileSync } from 'node:child_process'
import { mkdirSync, readdirSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import {
  cppChecks,
  parseSanitize,
  sanitizerCompileFlags,
  sanitizerLinkFlags,
  type SanitizerMode,
} from '../build/cpp-checks'
import { builderHome } from '../closure/nativeSkia'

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
  execFileSync(command, args, { stdio: 'inherit' })
}

function pkgConfig(...args: string[]) {
  return execFileSync('pkg-config', args, { encoding: 'utf8' }).trim()
}

export function linkLinuxHost({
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
  mkdirSync(output, { recursive: true })
  const markdown = join(here, '../markdown')
  const markdownBuild = join(output, 'markdown')
  run(process.execPath, [join(markdown, 'build.ts'), 'native', markdownBuild, compiler])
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
  run(compiler, ['-fPIC', '-x', 'c', '-c', protocolSource, '-o', protocolObject])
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
  run(compiler, [
    '-std=c++20',
    ...checks,
    ...sanitizerLinkFlags(sanitize),
    sanitize ? '-O1' : '-O2',
    '-fPIC',
    '-fvisibility=hidden',
    `-ffile-prefix-map=${resolve(here, '../../../..')}=/src/contrast`,
    `-ffile-prefix-map=${builderHome}=/build`,
    '-shared',
    '-I' + headers,
    ...[output, dirname(coreArchive), join(here, '..'), ...dawn].map(
      (path) => '-I' + path,
    ),
    ...pkgConfig('--cflags', ...dependencies, 'webkitgtk-6.0').split(/\s+/),
    ...[
      'Accessibility.cpp',
      'Bridge.cpp',
      'Desktop.cpp',
      'Controls.cpp',
      'Presentation.cpp',
      'WaylandTarget.cpp',
    ].map((file) => join(here, file)),
    join(markdown, 'host-markdown.cpp'),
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
    ...pkgConfig('--libs', ...dependencies).split(/\s+/),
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
  linkLinuxHost({
    output: resolve(out),
    coreArchive: resolve(core),
    skia: resolve(skia),
    libraries: resolve(libraries),
    headers: resolve(headers),
    compiler,
    sanitize,
  })
}
