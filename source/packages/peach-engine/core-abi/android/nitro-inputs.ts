import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  mkdirSync,
  readdirSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, join, relative, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { oneSpecFiles } from '../../../one-native-engine/src/nitroInputs'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { hashFileBytes } from '../build/file-hash'
import { hashTree, storedModule } from '../build/store'
import { compileAndroidObjects } from './compile-objects'
import type { AndroidClang } from './sdk'

const buildRequire = createRequire(import.meta.url)
const nitrogen = buildRequire.resolve('nitrogen/lib/index.js')
export const androidNitrogenInputs = [
  fileURLToPath(import.meta.url),
  buildRequire.resolve('nitrogen/package.json'),
]

export function generateAndroidNitro(
  project: string,
  nitro: string,
  specFiles: Iterable<string>,
  library: string,
  autolinking: Record<
    string,
    { android: { language: 'kotlin' | 'c++'; implementationClassName: string } }
  >,
) {
  const platform = oneNativeSources.platform
  for (const source of specFiles) {
    const target = join(project, 'platform', relative(platform, source))
    mkdirSync(dirname(target), { recursive: true })
    copyFileSync(source, target)
  }
  symlinkSync(dirname(nitro), join(project, 'node_modules'), 'junction')
  writeFileSync(
    join(project, 'nitro.json'),
    JSON.stringify({
      cxxNamespace: ['one'],
      ios: { iosModuleName: library },
      android: { androidNamespace: ['one'], androidCxxLibName: library },
      autolinking,
    }),
  )
  execFileSync('node', [nitrogen, 'platform/specs', '--out', 'nitrogen/generated'], {
    cwd: project,
    stdio: 'inherit',
    windowsHide: true,
  })
}

export async function androidNitroInputs(
  app: string,
  clang: AndroidClang,
  sharedRuntime: boolean,
) {
  const require = createRequire(resolve(app, 'package.json'))
  const nitro = dirname(require.resolve('react-native-nitro-modules/package.json'))
  const reactNative = dirname(require.resolve('react-native/package.json'))
  const cpp = join(nitro, 'cpp')
  const jsi = join(reactNative, 'ReactCommon/jsi')
  const logger = join(nitro, 'android/src/main/cpp/platform/NitroLogger.cpp')
  const hostSpecs = oneSpecFiles(
    ['OneAdaptive', 'OneLaunchScreen'].map((name) =>
      join(oneNativeSources.platform, 'specs', name + '.nitro.ts'),
    ),
  )
  const nitroSources = sharedRuntime ? [] : [logger]
  const nitroHeaders: string[] = []
  for (const name of readdirSync(cpp).sort()) {
    if (name === 'views' || name === 'turbomodule') continue
    const directory = join(cpp, name)
    for (const entry of readdirSync(directory, { withFileTypes: true })) {
      if (!entry.isFile()) continue
      const source = join(directory, entry.name)
      if (entry.name.endsWith('.cpp') && !sharedRuntime) nitroSources.push(source)
      if (entry.name.endsWith('.hpp')) nitroHeaders.push(source)
    }
  }
  const argumentsForObjects = [clang.target, '-std=c++20', '-fPIC', '-O2']
  const hash = createHash('sha256')
    .update(clang.cxx)
    .update(execFileSync(clang.cxx, [clang.target, '--version'], { windowsHide: true }))
    .update(String(sharedRuntime))
    .update(JSON.stringify(argumentsForObjects))
  hashFileBytes(hash, logger)
  for (const source of [...androidNitrogenInputs, ...hostSpecs])
    hashFileBytes(hash.update(basename(source)).update('\0'), source)
  for (const directory of [cpp, jsi]) hashTree(hash, directory)
  const compiled = await storedModule(
    'android-nitro',
    hash.digest('hex'),
    ['objects'],
    async (cache) => {
      const project = join(cache, 'one')
      rmSync(project, { force: true, recursive: true })
      generateAndroidNitro(project, nitro, hostSpecs, 'OneAndroidHost', {})
      const specs = join(project, 'nitrogen/generated/shared/c++')
      const include = join(cache, 'include')
      const exported = join(include, 'NitroModules')
      mkdirSync(exported, { recursive: true })
      for (const file of [...nitroHeaders, ...nitroSources])
        copyFileSync(file, join(exported, basename(file)))
      const sources = [
        ...readdirSync(specs)
          .sort()
          .filter((file) => file.endsWith('.cpp'))
          .map((file) => join(specs, file)),
        ...(sharedRuntime ? [] : [join(jsi, 'jsi/jsi.cpp')]),
        ...nitroSources.map((file) => join(exported, basename(file))),
      ]
      const objects = sources.map((_, index) => join(cache, `${index}.o`))
      await compileAndroidObjects(
        sources.map((source, index) => ({
          compiler: clang.cxx,
          args: [
            ...argumentsForObjects,
            '-I',
            include,
            '-I',
            exported,
            '-I',
            jsi,
            '-I',
            specs,
            '-c',
            source,
            '-o',
            objects[index],
          ],
        })),
      )
      return { objects }
    },
  )
  const include = join(compiled.directory, 'include')
  return [
    ...(sharedRuntime ? ['-DPEACH_ANDROID_SHARED_NITRO'] : []),
    '-I',
    include,
    '-I',
    join(include, 'NitroModules'),
    '-I',
    jsi,
    '-I',
    join(reactNative, 'ReactCommon'),
    '-I',
    join(compiled.directory, 'one/nitrogen/generated/shared/c++'),
    ...compiled.objects,
  ]
}
