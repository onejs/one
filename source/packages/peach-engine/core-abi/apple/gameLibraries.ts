import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { storedModule } from '../build/store'
import { hostImports } from './deferred-framework'
import type { GameLibrary } from '../world/libraries'

// a game library as static archives for an Apple sdk
export async function appleGameLibrary(
  { name, archives, inputs, build }: GameLibrary,
  sdk: 'iphoneos' | 'iphonesimulator' | 'macosx',
  sdkPath: string,
  deployment: string,
) {
  const clang = execFileSync('xcrun', ['--sdk', sdk, '--find', 'clang++'], {
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
  const configure = [
    '-DCMAKE_SYSTEM_NAME=' + (sdk === 'macosx' ? 'Darwin' : 'iOS'),
    '-DCMAKE_OSX_SYSROOT=' + sdkPath,
    '-DCMAKE_OSX_ARCHITECTURES=arm64',
    '-DCMAKE_OSX_DEPLOYMENT_TARGET=' + deployment,
    '-DCMAKE_CXX_COMPILER=' + clang,
  ]
  const hash = createHash('sha256')
    .update(JSON.stringify(configure))
    .update(execFileSync(clang, ['--version'], { windowsHide: true }))
  for (const path of [...inputs, join(sdkPath, 'SDKSettings.json')])
    hash.update(readFileSync(path))
  const { libraries } = await storedModule(
    `one-${name}-${sdk}`,
    hash.digest('hex').slice(0, 16),
    ['libraries'],
    async (directory) => {
      build(directory, configure)
      return {
        libraries: archives.map((archive) => join(directory, archive)),
      }
    },
  )
  return libraries
}

export async function iosGameLibrary(
  library: GameLibrary,
  sdk: 'iphoneos' | 'iphonesimulator',
  sdkPath: string,
  deployment: string,
) {
  // the deferred image binds to the host's embedded JavaScriptCore.
  return [
    '-Wl,-dead_strip',
    '-Wl,-exported_symbol,_' + library.entry,
    ...(await appleGameLibrary(library, sdk, sdkPath, deployment)),
  ]
}

// a game library as the dylib a Mac app opens on first use, and the symbols it takes from the app
export async function macGameLibrary(
  library: GameLibrary,
  output: string,
  sdkPath: string,
  deployment: string,
) {
  const file = `lib${library.framework}.dylib`
  const binary = join(output, file)
  const archives = await appleGameLibrary(library, 'macosx', sdkPath, deployment)
  execFileSync(
    'xcrun',
    [
      '--sdk',
      'macosx',
      'clang++',
      '-arch',
      'arm64',
      '-mmacosx-version-min=' + deployment,
      '-dynamiclib',
      '-Wl,-undefined,dynamic_lookup',
      '-Wl,-dead_strip',
      '-Wl,-install_name,@rpath/' + file,
      '-Wl,-exported_symbol,_' + library.entry,
      ...archives,
      '-o',
      binary,
    ],
    { windowsHide: true },
  )
  return { binary, exports: hostImports(binary) }
}
