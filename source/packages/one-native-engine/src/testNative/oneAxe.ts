// One's AXe: the AXe fork at a pinned revision with One's test input command, built
// against idb's frameworks. scripts/build-one-axe.ts packages the build the CLI downloads
import { spawnSync } from 'node:child_process'
import {
  cpSync,
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

export const AXE_REVISION = 'fc5749a74b04d125958d6c9bc8156bd56fdbf81d'
const IDB_REVISION = '604c51013438f0c3603b720a05a44b7c5b8f286d'
export const axeFrameworks = [
  'FBControlCore',
  'FBDeviceControl',
  'FBSimulatorControl',
  'XCTestBootstrap',
]

export const oneTestInputSource = fileURLToPath(
  new URL('./OneTestInput.swift', import.meta.url),
)

// unpacks the AXe and idb sources under root and links the frameworks swift build needs;
// headers is the idb checkout IDB_CHECKOUT_DIR names
export async function prepareOneAxeSource(root: string, frameworks: string) {
  const source = join(root, 'source')
  if (!existsSync(join(source, '.unpacked'))) {
    await unpack('natew/AXe', AXE_REVISION, source)
  }
  const main = join(source, 'Sources/AXe/main.swift')
  const registration = 'HIDBrokerCommand.self,\n            OneTestInput.self'
  const entry = readFileSync(main, 'utf8')
  if (!entry.includes(registration)) {
    if (!entry.includes('HIDBrokerCommand.self'))
      throw new Error('The pinned AXe source cannot register the One test input')
    writeFileSync(main, entry.replace('HIDBrokerCommand.self', registration))
  }
  writeFileSync(
    join(source, 'Sources/AXe/Commands/OneTestInput.swift'),
    readFileSync(oneTestInputSource),
  )
  const headers = join(root, 'idb')
  if (!existsSync(join(headers, '.unpacked'))) {
    await unpack('cameroncooke/idb', IDB_REVISION, headers, 'PrivateHeaders/')
  }
  for (const name of axeFrameworks) {
    const bundle = join(source, 'build_products/XCFrameworks', `${name}.xcframework`)
    const libraryName = `${name}.framework`
    const library = join(bundle, 'macos-arm64_x86_64', libraryName)
    // the copy is remade on every build: a copy kept from an earlier install of
    // the frameworks lacks headers the current one has, and swiftpm rebuilds from it
    if (name === 'FBSimulatorControl') rmSync(library, { recursive: true, force: true })
    if (!existsSync(library)) {
      mkdirSync(join(bundle, 'macos-arm64_x86_64'), { recursive: true })
      if (name === 'FBSimulatorControl') {
        cpSync(join(frameworks, libraryName), library, {
          recursive: true,
          verbatimSymlinks: true,
        })
        // swift 6.4 reconstructs the 6.3 framework interface. qualify neither
        // name with its identically named class; the native library stays unchanged.
        const modules = join(library, 'Modules/FBSimulatorControl.swiftmodule')
        for (const entry of readdirSync(modules)) {
          if (!entry.endsWith('.swiftinterface')) continue
          const interfacePath = join(modules, entry)
          writeFileSync(
            interfacePath,
            readFileSync(interfacePath, 'utf8')
              .replaceAll('FBSimulatorControl.', '')
              .replaceAll('IOSurface.IOSurface', 'IOSurface'),
          )
        }
      } else {
        symlinkSync(join(frameworks, libraryName), library, 'dir')
      }
    }
    writeFileSync(join(bundle, 'Info.plist'), xcframeworkInfo(libraryName))
  }
  return { source, headers }
}

async function unpack(
  repository: string,
  revision: string,
  destination: string,
  subtree?: string,
) {
  const response = await fetch(
    `https://codeload.github.com/${repository}/tar.gz/${revision}`,
    { signal: AbortSignal.timeout(60_000) },
  )
  if (!response.ok) throw new Error(`${repository} archive: HTTP ${response.status}`)
  const archive = Buffer.from(await response.arrayBuffer())
  mkdirSync(destination, { recursive: true })
  const extract = spawnSync(
    'tar',
    [
      '-xzf',
      '-',
      '-C',
      destination,
      '--strip-components=1',
      ...(subtree ? [`*/${subtree}*`] : []),
    ],
    { input: archive, encoding: 'utf8' },
  )
  if (extract.error || extract.status !== 0) {
    throw new Error(
      `${repository} archive did not unpack: ${extract.error?.message ?? extract.stderr.trim()}`,
    )
  }
  writeFileSync(join(destination, '.unpacked'), '')
}

function xcframeworkInfo(libraryName: string) {
  return `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>AvailableLibraries</key>
	<array>
		<dict>
			<key>LibraryIdentifier</key>
			<string>macos-arm64_x86_64</string>
			<key>LibraryPath</key>
			<string>${libraryName}</string>
			<key>SupportedArchitectures</key>
			<array>
				<string>arm64</string>
				<string>x86_64</string>
			</array>
			<key>SupportedPlatform</key>
			<string>macos</string>
		</dict>
	</array>
	<key>CFBundlePackageType</key>
	<string>XFWK</string>
	<key>XCFrameworkFormatVersion</key>
	<string>1.0</string>
</dict>
</plist>
`
}
