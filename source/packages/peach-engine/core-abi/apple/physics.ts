import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { storedModule } from '../build/store'
import { buildPhysics, physicsInputs } from '../world/physics/build'

// one/game's Jolt physics as static libraries for an Apple sdk
export async function applePhysics(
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
  for (const path of [...physicsInputs, join(sdkPath, 'SDKSettings.json')])
    hash.update(readFileSync(path))
  const { libraries } = await storedModule(
    'one-physics-' + sdk,
    hash.digest('hex').slice(0, 16),
    ['libraries'],
    async (directory) => {
      buildPhysics(directory, configure)
      return {
        libraries: [
          join(directory, 'libOnePhysics.a'),
          join(directory, '_deps/jolt-build/libJolt.a'),
        ],
      }
    },
  )
  return libraries
}

export async function iosPhysics(
  sdk: 'iphoneos' | 'iphonesimulator',
  sdkPath: string,
  deployment: string,
) {
  // the deferred image binds to the host's embedded JavaScriptCore.
  return [
    '-Wl,-dead_strip',
    '-Wl,-exported_symbol,_one_game_create_physics',
    ...(await applePhysics(sdk, sdkPath, deployment)),
  ]
}
