import { afterEach, describe, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, realpathSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { applePackageInputs } from './app-inputs'

type Slice = {
  identifier: string
  path: string
  platform: string
  variant?: string
  architectures?: string[]
}

const directories: string[] = []
afterEach(() => {
  for (const directory of directories.splice(0))
    rmSync(directory, { recursive: true, force: true })
})

function packageRoot(manifest: object) {
  const root = realpathSync(mkdtempSync(join(tmpdir(), 'one-apple-package-')))
  directories.push(root)
  writeFileSync(join(root, 'package.json'), JSON.stringify(manifest))
  return root
}

function xcframework(root: string, path: string, slices: Slice[]) {
  const directory = join(root, path)
  for (const slice of slices)
    mkdirSync(join(directory, slice.identifier, slice.path), { recursive: true })
  const libraries = slices.map(
    ({ identifier, path, platform, variant, architectures = ['arm64'] }) => `<dict>
<key>LibraryIdentifier</key><string>${identifier}</string>
<key>LibraryPath</key><string>${path}</string>
<key>SupportedArchitectures</key><array>${architectures.map((name) => `<string>${name}</string>`).join('')}</array>
<key>SupportedPlatform</key><string>${platform}</string>
${variant ? `<key>SupportedPlatformVariant</key><string>${variant}</string>` : ''}
</dict>`,
  )
  writeFileSync(
    join(directory, 'Info.plist'),
    `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>AvailableLibraries</key><array>${libraries.join('')}</array>
<key>CFBundlePackageType</key><string>XFWK</string>
<key>XCFrameworkFormatVersion</key><string>1.0</string>
</dict></plist>`,
  )
  return directory
}

const appleSlices = (path: string): Slice[] => [
  { identifier: 'ios-arm64', path, platform: 'ios' },
  {
    identifier: 'ios-arm64_x86_64-simulator',
    path,
    platform: 'ios',
    variant: 'simulator',
    architectures: ['arm64', 'x86_64'],
  },
  {
    identifier: 'ios-arm64_x86_64-maccatalyst',
    path,
    platform: 'ios',
    variant: 'maccatalyst',
    architectures: ['arm64', 'x86_64'],
  },
  {
    identifier: 'macos-arm64_x86_64',
    path,
    platform: 'macos',
    architectures: ['arm64', 'x86_64'],
  },
]

function nativeScriptPackage() {
  const root = packageRoot({
    name: '@nativescript/one',
    one: {
      apple: {
        staticLibraries: ['apple/NativeScriptOne.xcframework'],
        frameworks: ['apple/NativeScript.xcframework'],
        resources: ['apple/metadata.bin'],
      },
    },
  })
  const library = xcframework(
    root,
    'apple/NativeScriptOne.xcframework',
    appleSlices('libNativeScriptOne.a'),
  )
  const framework = xcframework(
    root,
    'apple/NativeScript.xcframework',
    appleSlices('NativeScript.framework'),
  )
  writeFileSync(join(root, 'apple/metadata.bin'), '')
  return { root, library, framework }
}

describe('applePackageInputs', () => {
  test('ignores packages without one.apple', () => {
    const root = packageRoot({ name: 'plain', one: { android: {} } })
    expect(applePackageInputs([root], 'iphoneos')).toEqual({
      linkFlags: [],
      frameworks: [],
      resources: [],
    })
  })

  test('selects the slice for each sdk', () => {
    const { root, library, framework } = nativeScriptPackage()
    for (const [sdk, identifier] of [
      ['iphoneos', 'ios-arm64'],
      ['iphonesimulator', 'ios-arm64_x86_64-simulator'],
      ['macosx', 'macos-arm64_x86_64'],
    ] as const)
      expect(applePackageInputs([root], sdk)).toEqual({
        linkFlags: [
          '-Wl,-force_load,' + join(library, identifier, 'libNativeScriptOne.a'),
        ],
        frameworks: [join(framework, identifier, 'NativeScript.framework')],
        resources: [join(root, 'apple/metadata.bin')],
      })
  })

  test('force loads the binary of a static framework', () => {
    const root = packageRoot({
      name: 'static-framework',
      one: { apple: { staticLibraries: ['Static.xcframework'] } },
    })
    const library = xcframework(
      root,
      'Static.xcframework',
      appleSlices('Static.framework'),
    )
    expect(applePackageInputs([root], 'iphoneos').linkFlags).toEqual([
      '-Wl,-force_load,' + join(library, 'ios-arm64/Static.framework/Static'),
    ])
  })

  test('names the package and sdk when no slice matches', () => {
    const root = packageRoot({
      name: 'device-only',
      one: { apple: { staticLibraries: ['Lib.xcframework'] } },
    })
    xcframework(root, 'Lib.xcframework', [
      { identifier: 'ios-arm64', path: 'libLib.a', platform: 'ios' },
      {
        identifier: 'ios-x86_64-simulator',
        path: 'libLib.a',
        platform: 'ios',
        variant: 'simulator',
        architectures: ['x86_64'],
      },
    ])
    expect(() => applePackageInputs([root], 'iphonesimulator')).toThrow(
      'device-only Lib.xcframework has no arm64 iphonesimulator library',
    )
    expect(() => applePackageInputs([root], 'macosx')).toThrow(
      'device-only Lib.xcframework has no arm64 macosx library',
    )
  })

  test('rejects a framework slice that is not a framework', () => {
    const root = packageRoot({
      name: 'archive',
      one: { apple: { frameworks: ['Lib.xcframework'] } },
    })
    xcframework(root, 'Lib.xcframework', appleSlices('libLib.a'))
    expect(() => applePackageInputs([root], 'iphoneos')).toThrow('non-framework')
  })

  test('rejects two frameworks with one name', () => {
    const first = nativeScriptPackage()
    const second = nativeScriptPackage()
    expect(() => applePackageInputs([first.root, second.root], 'iphoneos')).toThrow(
      '@nativescript/one embeds a second NativeScript.framework',
    )
  })

  for (const path of ['/tmp/Lib.xcframework', '../Lib.xcframework', '.', 'a/../..'])
    test('rejects the path ' + path, () => {
      const root = packageRoot({
        name: 'escaping',
        one: { apple: { staticLibraries: [path] } },
      })
      expect(() => applePackageInputs([root], 'iphoneos')).toThrow(
        'escaping one.apple.staticLibraries paths must be inside the package: ' + path,
      )
    })

  test('rejects a missing file', () => {
    const root = packageRoot({
      name: 'missing',
      one: { apple: { resources: ['a.bin'] } },
    })
    expect(() => applePackageInputs([root], 'iphoneos')).toThrow(
      'missing is missing a.bin',
    )
  })

  test('rejects malformed declarations', () => {
    for (const [apple, message] of [
      [[], 'requires a JSON object at one.apple'],
      [
        { staticLibraries: 'Lib.xcframework' },
        'string array at one.apple.staticLibraries',
      ],
      [{ resources: [1] }, 'string array at one.apple.resources'],
      [{ framework: [] }, 'unknown one.apple field framework'],
    ] as const) {
      const root = packageRoot({ name: 'malformed', one: { apple } })
      expect(() => applePackageInputs([root], 'iphoneos')).toThrow(message)
    }
  })
})
