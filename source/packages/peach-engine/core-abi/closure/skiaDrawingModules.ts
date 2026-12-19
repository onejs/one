import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { cpSync, existsSync, readFileSync, writeFileSync } from 'node:fs'
import { basename, delimiter, dirname, join, relative } from 'node:path'
import { fileURLToPath } from 'node:url'
import { iosFleetObjects } from '../build/ios-fleet-objects'
import { hashTree, storedModule } from '../build/store'
import { builderHome } from './nativeSkia'
import { skiaDrawingCache } from './skiaDrawingCache'

const moduleTargets: ReadonlyArray<readonly [string, 'svg' | 'shaping']> = [
  ['obj/modules/svg/svg.ninja', 'svg'],
  ['obj/modules/skresources/skresources.ninja', 'svg'],
  ['obj/modules/skunicode/skunicode_libgrapheme.ninja', 'shaping'],
  ['obj/third_party/libgrapheme/libgrapheme.ninja', 'shaping'],
  ['obj/third_party/icu_bidi/icu_bidi.ninja', 'shaping'],
  ['obj/third_party/expat/expat.ninja', 'svg'],
  ['obj/xml.ninja', 'svg'],
]

export async function skiaDrawingModules(
  skia: string,
  args: string,
  // a header folder the patched sources include by name; the module compiles
  // its own copy so its key names no checkout
  includes: string | undefined,
  sdkPath: string,
  compilerVersion: string,
  slots: number,
  archiver: string,
  wasm: boolean,
  modules: 'all' | 'svg' | 'shaping' = 'all',
) {
  const sdkSettings =
    sdkPath && existsSync(join(sdkPath, 'SDKSettings.json'))
      ? readFileSync(join(sdkPath, 'SDKSettings.json'), 'utf8')
      : sdkPath
  const hash = createHash('sha256')
    .update(
      JSON.stringify([
        skia.replaceAll(builderHome, '/build'),
        sdkSettings,
        compilerVersion.split('\n')[0] ?? compilerVersion,
        args.replaceAll(builderHome, '/build'),
        archiver,
        wasm,
        modules,
      ]),
    )
    .update(readFileSync(fileURLToPath(import.meta.url)))
  if (includes) hashTree(hash, includes)
  const key = hash.digest('hex').slice(0, 16)
  const module = await storedModule(
    'skia-drawing',
    key,
    ['archives'],
    async (directory, _previous, siblings) => {
      const archive = join(
        directory,
        modules === 'svg' ? 'libpeachsvg.a' : 'libpeachdrawing.a',
      )
      const fleet =
        !wasm && sdkPath ? iosFleetObjects(directory, 'skia-drawing', key) : undefined
      if (await fleet?.restore()) {
        if (existsSync(archive)) return { archives: [archive] }
      }
      const environment = {
        ...process.env,
        ...(sdkPath ? { SDKROOT: sdkPath, IPHONEOS_DEPLOYMENT_TARGET: '17.0' } : {}),
        ...(wasm
          ? {
              PATH: dirname(archiver) + delimiter + process.env.PATH,
              EMCC_CFLAGS: '-Oz',
            }
          : {}),
      }
      const reuse = !wasm && Boolean(sdkPath) && !includes
      const run = (command: string, flags: string[]) => {
        const result = spawnSync(command, flags, {
          cwd: directory,
          env: environment,
          stdio: 'inherit',
          windowsHide: true,
        })
        if (result.error) throw result.error
        if (result.status !== 0)
          throw new Error(`${command} failed building Skia drawing modules`)
      }
      if (includes)
        cpSync(includes, join(directory, 'include', basename(includes)), {
          recursive: true,
        })
      writeFileSync(
        join(directory, 'args.gn'),
        [
          ...args
            .trim()
            .split('\n')
            .filter(
              (line) =>
                !/^skia_use_(?:expat|system_expat|libgrapheme)\s*=/.test(line) &&
                !(includes && /^extra_cflags\s*=/.test(line)) &&
                !(!wasm && /^skia_use_dawn\s*=/.test(line)) &&
                !(wasm && /^is_canvaskit\s*=/.test(line)),
            ),
          wasm ? 'is_canvaskit = false' : 'skia_use_dawn = false',
          ...(reuse
            ? [
                `extra_cflags += ${JSON.stringify([
                  `-ffile-prefix-map=${relative(directory, dirname(skia))}=/build/skia`,
                ])}`,
              ]
            : []),
          'skia_use_expat = true',
          'skia_use_system_expat = false',
          'skia_use_libgrapheme = ' + String(modules !== 'svg'),
          ...(includes
            ? [`extra_cflags = ${JSON.stringify(['-I' + join(directory, 'include')])}`]
            : []),
          '',
        ].join('\n'),
      )
      run(join(skia, 'bin/gn'), ['gen', directory, '--root=' + skia])
      // full GN archives flatten dependencies, including objects already in the core
      const objects = moduleTargets.flatMap(([target, group]) => {
        if (modules !== 'all' && modules !== group) return []
        const path = join(directory, target)
        const ninja = readFileSync(path, 'utf8')
        // gn's standalone wasm configuration adds threads to every target.
        if (wasm)
          writeFileSync(
            path,
            ninja.replace(/^cflags = .*$/gm, (line) => line.replace(' -pthread', '')),
          )
        const inputs = [...ninja.matchAll(/^build (obj\/[^ ]+\.o):/gm)].map(
          ([, path]) => path,
        )
        if (!inputs.length)
          throw new Error(`Skia drawing target has no objects: ${target}`)
        return inputs
      })
      const cache = reuse
        ? skiaDrawingCache(
            directory,
            skia,
            objects,
            compilerVersion,
            sdkSettings,
            siblings,
            environment,
          )
        : undefined
      const pending = cache?.pending ?? objects
      if (cache)
        console.log(
          `Skia drawing: compiling ${pending.length} of ${objects.length} objects`,
        )
      if (pending.length)
        run(wasm ? join(skia, 'third_party/ninja/ninja') : 'ninja', [
          '-j' + slots,
          ...pending,
        ])
      run(
        archiver,
        archiver === 'libtool'
          ? ['-static', '-o', archive, ...objects]
          : ['rcs', archive, ...objects],
      )
      cache?.save()
      await fleet?.publish()
      return { archives: [archive] }
    },
  )
  return module.archives
}
