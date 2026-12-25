import { expect, test } from 'bun:test'
import { join } from 'node:path'
import {
  androidBuildTools,
  androidBuildToolsVersion,
  androidClang,
  androidEmulator,
  androidNdkTool,
  androidNdkToolchain,
  androidSdkLocation,
} from './sdk'

test('the SDK lies where Android Studio installs it on each host', () => {
  const home = join('home', 'dev')
  expect(androidSdkLocation({ platform: 'darwin', environment: {}, home })).toBe(
    join(home, 'Library/Android/sdk'),
  )
  expect(androidSdkLocation({ platform: 'linux', environment: {}, home })).toBe(
    join(home, 'Android/Sdk'),
  )
  expect(
    androidSdkLocation({
      platform: 'win32',
      environment: { LOCALAPPDATA: join('C:', 'Users', 'dev', 'AppData', 'Local') },
      home,
    }),
  ).toBe(join('C:', 'Users', 'dev', 'AppData', 'Local', 'Android/Sdk'))
})

test('a variable naming the SDK wins on every host', () => {
  for (const platform of ['darwin', 'linux', 'win32'] as const) {
    expect(
      androidSdkLocation({
        platform,
        environment: { ANDROID_HOME: 'sdk' },
        home: 'home',
      }),
    ).toBe('sdk')
    expect(
      androidSdkLocation({
        platform,
        environment: { ANDROID_SDK_ROOT: 'root' },
        home: 'home',
      }),
    ).toBe('root')
  }
})

test('the native build tools carry the host executable suffix and the Java ones are jars', () => {
  const directory = join('sdk', 'build-tools', androidBuildToolsVersion)
  expect(androidBuildTools('sdk', 'win32')).toEqual({
    directory,
    aapt2: join(directory, 'aapt2.exe'),
    zipalign: join(directory, 'zipalign.exe'),
    d8: join(directory, 'lib', 'd8.jar'),
    apksigner: join(directory, 'lib', 'apksigner.jar'),
  })
  for (const platform of ['darwin', 'linux'] as const)
    expect(androidBuildTools('sdk', platform)).toMatchObject({
      aapt2: join(directory, 'aapt2'),
      zipalign: join(directory, 'zipalign'),
    })
})

test('the emulator carries the host executable suffix', () => {
  expect(androidEmulator('sdk', 'win32')).toBe(join('sdk', 'emulator', 'emulator.exe'))
  for (const platform of ['darwin', 'linux'] as const)
    expect(androidEmulator('sdk', platform)).toBe(join('sdk', 'emulator', 'emulator'))
})

test('the NDK toolchain is the one built for the host', () => {
  const prebuilt = join('ndk', 'toolchains/llvm/prebuilt')
  expect(androidNdkToolchain('ndk', 'darwin')).toBe(join(prebuilt, 'darwin-x86_64'))
  expect(androidNdkToolchain('ndk', 'linux')).toBe(join(prebuilt, 'linux-x86_64'))
  expect(androidNdkToolchain('ndk', 'win32')).toBe(join(prebuilt, 'windows-x86_64'))
  expect(androidNdkTool('ndk', 'llvm-strip', 'win32')).toBe(
    join(prebuilt, 'windows-x86_64', 'bin', 'llvm-strip.exe'),
  )
  expect(androidNdkTool('ndk', 'llvm-strip', 'linux')).toBe(
    join(prebuilt, 'linux-x86_64', 'bin', 'llvm-strip'),
  )
  expect(() => androidNdkToolchain('ndk', 'freebsd')).toThrow('freebsd')
})

test('an Android compile starts the NDK clang driver and names its target', () => {
  const windows = join('ndk', 'toolchains/llvm/prebuilt', 'windows-x86_64', 'bin')
  expect(androidClang('ndk', 'aarch64', 'win32')).toEqual({
    cc: join(windows, 'clang.exe'),
    cxx: join(windows, 'clang++.exe'),
    target: '--target=aarch64-linux-android29',
  })
  const linux = join('ndk', 'toolchains/llvm/prebuilt', 'linux-x86_64', 'bin')
  expect(androidClang('ndk', 'x86_64', 'linux')).toEqual({
    cc: join(linux, 'clang'),
    cxx: join(linux, 'clang++'),
    target: '--target=x86_64-linux-android29',
  })
})
