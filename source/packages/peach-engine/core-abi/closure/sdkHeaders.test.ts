import { expect, test } from 'bun:test'
import { isImmutableSdkHeader } from './sdkHeaders'

test('an NDK sysroot or clang header is an SDK header on Windows as on Linux and macOS', () => {
  for (const ndk of [
    'D:/android/sdk/ndk/27.1.12297006/toolchains/llvm/prebuilt/windows-x86_64',
    '/home/dev/Android/Sdk/ndk/27.1.12297006/toolchains/llvm/prebuilt/linux-x86_64',
    '/Users/dev/Library/Android/sdk/ndk/27.1.12297006/toolchains/llvm/prebuilt/darwin-x86_64',
  ]) {
    expect(isImmutableSdkHeader(`${ndk}/sysroot/usr/include/stdio.h`)).toBe(true)
    expect(isImmutableSdkHeader(`${ndk}/lib/clang/18/include/stddef.h`)).toBe(true)
    expect(isImmutableSdkHeader(`${ndk}/share/notes.h`)).toBe(false)
  }
})

test('an Apple SDK or Xcode toolchain header is an SDK header', () => {
  const developer = '/Applications/Xcode.app/Contents/Developer'
  for (const path of [
    `${developer}/Platforms/iPhoneOS.platform/Developer/SDKs/iPhoneOS.sdk/System/Library/Frameworks/UIKit.framework/Headers/UIKit.h`,
    `${developer}/Platforms/iPhoneOS.platform/Developer/SDKs/iPhoneOS.sdk/usr/include/stdio.h`,
    `${developer}/Toolchains/XcodeDefault.xctoolchain/usr/include/c++/v1/vector`,
  ])
    expect(isImmutableSdkHeader(path)).toBe(true)
})

test('a header of the wasm SDK keys by its content', () => {
  expect(isImmutableSdkHeader('/opt/one/share/WASI.sdk/usr/include/stdio.h')).toBe(false)
})

test('a project header is no SDK header', () => {
  expect(isImmutableSdkHeader('D:/work/app/cpp/Greeting.hpp')).toBe(false)
  expect(isImmutableSdkHeader('/home/dev/app/cpp/Greeting.hpp')).toBe(false)
  expect(isImmutableSdkHeader('/home/dev/app/sysroot/usr/include/Greeting.hpp')).toBe(
    false,
  )
})
