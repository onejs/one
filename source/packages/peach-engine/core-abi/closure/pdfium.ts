// the native pdf host: PDFium from the same pinned units the browser's pdf module
// compiles (vendor/pdfium/runtime.json), archived once per manifest, compiler and
// sdk in the module store and the fleet cache, so an engine rebuild recompiles
// only native/peach/pdf. the engine links one relocatable object exporting only
// pdf_abi.h, so PDFium's own ICU, freetype, harfbuzz and zlib never meet Skia's.
import { execFile, execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { parallelLimit } from '../../scripts/canvaskit-build-utils'
import {
  upstreamClientFlags,
  upstreamManifests,
  upstreamUnits,
} from '../../scripts/canvaskit-upstream'
import { iosFleetObjects } from '../build/ios-fleet-objects'
import { storedModule } from '../build/store'

export const pdfHostSources = ['peach/pdf/pdf_host.cpp', 'peach/pdf/pdf_abi_side.cpp']

// the engine's codegen, without its include roots and defines, whose freetype and
// icu configurations are not PDFium's
const codegen = [
  '-O2',
  '-DNDEBUG',
  '-fno-exceptions',
  '-ffunction-sections',
  '-fdata-sections',
  `-ffile-prefix-map=${homedir()}=/build`,
]
const cxx = ['-std=c++20', '-fno-rtti', ...codegen]

// the flags a native/peach/pdf source compiles with: fpdfsdk's own, so PDFium's
// types have the same layout on both sides
export const pdfHostFlags = (native: string) => [
  ...cxx,
  ...upstreamClientFlags('pdfium', 'fpdfsdk_fpdfsdk'),
  '-I' + native,
]

// PDFium's upstream units as one static archive
async function pdfiumArchive(slots: number): Promise<string> {
  const darwin = process.platform === 'darwin'
  const hash = createHash('sha256')
    .update(process.platform)
    .update(
      execFileSync('clang++', ['--version'], {
        encoding: 'utf8',
        windowsHide: true,
      }).split('\n')[0]!,
    )
  if (darwin) {
    // runner-toolchain-platform: darwin
    const sdk = execFileSync('xcrun', ['--sdk', 'macosx', '--show-sdk-path'], {
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
    hash.update(readFileSync(join(sdk, 'SDKSettings.json')))
  }
  const key = hash
    .update(readFileSync(upstreamManifests.pdfium))
    .update(readFileSync(fileURLToPath(import.meta.url)))
    .digest('hex')
    .slice(0, 16)
  const module = await storedModule('pdfium', key, ['archives'], async (directory) => {
    const archive = join(directory, 'libpdfium.a')
    const fleet = iosFleetObjects(directory, 'pdfium', key)
    if ((await fleet?.restore()) && existsSync(archive)) return { archives: [archive] }
    const objects = join(directory, 'objects')
    rmSync(objects, { recursive: true, force: true })
    mkdirSync(objects)
    const units = upstreamUnits('pdfium', darwin ? 'darwin' : 'portable').map((unit) => {
      const object = join(objects, `${unit.library}-${unit.label}.o`)
      return {
        object,
        args: [
          ...(unit.language === 'c' ? ['-x', 'c', ...codegen] : cxx),
          ...unit.flags,
          '-w',
          '-c',
          unit.source,
          '-o',
          object,
        ],
      }
    })
    console.log(`PDFium: compiling ${units.length} native objects`)
    await parallelLimit(
      slots,
      units,
      ({ args }) =>
        new Promise<void>((done, fail) =>
          execFile(
            'clang++',
            args,
            {
              maxBuffer: 1 << 26,
              windowsHide: true,
            },
            (error, _stdout, stderr) =>
              error ? fail(new Error(`PDFium: ${args.at(-3)}\n${stderr}`)) : done(),
          ),
        ),
    )
    const list = join(directory, 'objects.filelist')
    writeFileSync(list, units.map(({ object }) => object).join('\n') + '\n')
    if (darwin)
      execFileSync(
        'libtool',
        ['-static', '-no_warning_for_no_symbols', '-o', archive, '-filelist', list],
        { windowsHide: true },
      )
    else execFileSync('ar', ['rcs', archive, '@' + list], { windowsHide: true })
    rmSync(objects, { recursive: true, force: true })
    rmSync(list)
    await fleet?.publish()
    return { archives: [archive] }
  })
  return module.archives[0]!
}

// the host's objects and the members of PDFium they reach, as one object
export async function bundlePdfHost(objects: string[], bundle: string, slots: number) {
  const archive = await pdfiumArchive(slots)
  rmSync(bundle, { force: true })
  if (process.platform === 'darwin') {
    execFileSync(
      'ld',
      ['-r', '-exported_symbol', '_peach_pdf_*', '-o', bundle, ...objects, archive],
      { windowsHide: true },
    )
    return
  }
  // dissolve comdat groups so the bundle keeps its own copies once only peach_pdf_* stays global
  execFileSync(
    'ld',
    ['-r', '--force-group-allocation', '-o', bundle, ...objects, archive],
    { windowsHide: true },
  )
  execFileSync('objcopy', ['--wildcard', '--keep-global-symbol=peach_pdf_*', bundle], {
    windowsHide: true,
  })
}
