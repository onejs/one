import { execFileSync } from 'node:child_process'
import { mkdirSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import type { AppleDevTarget } from '../../../one-native-engine/src/devTarget'

export type AppleSDK = 'iphoneos' | 'iphonesimulator' | 'macosx'

export function appleSDK(target: AppleDevTarget): AppleSDK {
  return target === 'ios' ? 'iphoneos' : target === 'macos' ? 'macosx' : 'iphonesimulator'
}

export function appleTarget(sdk: AppleSDK, deploymentTarget: string) {
  if (!/^\d+\.\d+(?:\.\d+)?$/.test(deploymentTarget))
    throw new Error('Apple deployment target must be a numeric version')
  return sdk === 'macosx'
    ? 'arm64-apple-macos' + deploymentTarget
    : 'arm64-apple-ios' +
        deploymentTarget +
        (sdk === 'iphonesimulator' ? '-simulator' : '')
}

export function linkAppleProgram({
  sdk,
  sdkPath,
  deploymentTarget,
  inputs,
  program,
  binary,
}: {
  sdk: AppleSDK
  sdkPath: string
  deploymentTarget: string
  inputs: readonly string[]
  program: string
  binary: string
}) {
  mkdirSync(dirname(binary), { recursive: true })
  // runner-toolchain-platform: darwin
  execFileSync(
    'xcrun',
    [
      '--sdk',
      sdk,
      'clang++',
      '-target',
      appleTarget(sdk, deploymentTarget),
      '-Wl,-dead_strip',
      ...(sdk === 'macosx' ? ['-Wl,-dead_strip_dylibs'] : []),
      '-Wl,-exported_symbol,_main',
      // native code can resolve the executable header by name.
      ...(sdk === 'macosx' ? [] : ['-Wl,-exported_symbol,__mh_execute_header']),
      '-Wl,-sectcreate,__TEXT,__bun,' + program,
      '-Wl,-sectalign,__TEXT,__bun,0x4000',
      ...inputs,
      '-L' + join(sdkPath, 'usr/lib/swift'),
      // the toolchain holds the static swift c++ interop libraries nitro links
      '-L' +
        resolve(
          // runner-toolchain-platform: darwin
          execFileSync('xcrun', ['--sdk', sdk, '-f', 'swiftc'], {
            encoding: 'utf8',
          }).trim(),
          '../../lib/swift',
          sdk,
        ),
      '-Wl,-rpath,/usr/lib/swift',
      '-o',
      binary,
    ],
    { stdio: 'inherit' },
  )
}
