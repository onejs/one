import { expect, test } from 'bun:test'
import { androidCompiler } from './compiler'

const linuxFiles = {
  linuxVM: '/opt/one/bin/one-linux-vm',
  kernel: '/opt/one/runtime/Image',
  sysroot: '/app/.one/native/android/android-sysroot',
  bun: '/opt/one/runtime/bun',
  emulator: undefined,
}

const windowsFiles = {
  linuxVM: 'C:\\one\\bin\\one-linux-vm',
  kernel: 'C:\\one\\runtime\\Image',
  sysroot: 'D:\\app\\.one\\native\\android\\android-sysroot',
  bun: 'C:\\one\\runtime\\bun',
  emulator: 'C:\\one\\runtime\\qemu-aarch64',
}

const variables = { NODE_ENV: 'production', BUN_AOT_REPLACE_WRITTEN: '1' }

test('Linux runs the compiler through the bionic loader on its own paths and environment', () => {
  const compiler = androidCompiler('linux', linuxFiles)
  expect(compiler.command).toEqual([
    '/usr/bin/env',
    'LD_LIBRARY_PATH=/app/.one/native/android/android-sysroot/system/lib64',
    '/app/.one/native/android/android-sysroot/system/bin/linker64',
    '/opt/one/runtime/bun',
  ])
  expect(compiler.path('/app/entry.js')).toBe('/app/entry.js')
  expect(compiler.environment({ PATH: '/usr/bin' }, variables)).toEqual({
    PATH: '/usr/bin',
    ...variables,
  })
})

test('an Apple silicon Mac runs the compiler in its Linux VM on shared paths', () => {
  const compiler = androidCompiler('linux-vm', linuxFiles)
  expect(compiler.command).toEqual([
    '/opt/one/bin/one-linux-vm',
    '/opt/one/runtime/Image',
    '/app/.one/native/android/android-sysroot',
    '/opt/one/runtime/bun',
  ])
  expect(compiler.path('/app/entry.js')).toBe('/app/entry.js')
  expect(compiler.environment({}, variables)).toEqual(variables)
})

test('Windows runs the compiler in WSL, naming every host path as WSL mounts it', () => {
  const compiler = androidCompiler('wsl', windowsFiles, () => '/mnt/')
  expect(compiler.command).toEqual([
    'wsl.exe',
    '--exec',
    '/mnt/c/one/runtime/qemu-aarch64',
    '-L',
    '/mnt/d/app/.one/native/android/android-sysroot',
    '/mnt/c/one/runtime/bun',
  ])
  expect(compiler.path('D:\\app\\.one\\native\\android\\libbun.so')).toBe(
    '/mnt/d/app/.one/native/android/libbun.so',
  )
})

test('WSL carries the compiler’s variables in, beside those WSLENV already names', () => {
  const compiler = androidCompiler('wsl', windowsFiles, () => '/mnt/')
  expect(
    compiler.environment({ PATH: 'C:\\bin', WSLENV: 'USERPROFILE/p' }, variables),
  ).toEqual({
    PATH: 'C:\\bin',
    ...variables,
    WSLENV: 'USERPROFILE/p:NODE_ENV:BUN_AOT_REPLACE_WRITTEN',
  })
  expect(compiler.environment({}, variables).WSLENV).toBe(
    'NODE_ENV:BUN_AOT_REPLACE_WRITTEN',
  )
})
