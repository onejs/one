import { execFileSync } from 'node:child_process'
import { mkdirSync, writeFileSync } from 'node:fs'
import { basename, join, resolve } from 'node:path'
import type { SwiftToolchain } from '../build/swift-module'

export async function linkDeferredAppleFramework(
  toolchain: Pick<SwiftToolchain, 'sdk' | 'sdkPath' | 'target' | 'run'> & {
    deploymentTarget: string
  },
  output: string,
  module: string,
  inputs: readonly string[],
) {
  const framework = join(output, 'deferred-frameworks', module + '.framework')
  mkdirSync(framework, { recursive: true })
  writeFileSync(
    join(framework, 'Info.plist'),
    `<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>dev.one.native.${module.replace(/[^A-Za-z0-9.-]/g, '-')}</string>
<key>CFBundleExecutable</key><string>${module}</string>
<key>CFBundlePackageType</key><string>FMWK</string>
<key>CFBundleShortVersionString</key><string>1.0</string>
<key>CFBundleVersion</key><string>1</string>
<key>MinimumOSVersion</key><string>${toolchain.deploymentTarget}</string>
</dict></plist>`,
  )
  const binary = join(framework, module)
  const swift = execFileSync('xcrun', ['--sdk', toolchain.sdk, '-f', 'swiftc'], {
    encoding: 'utf8',
  }).trim()
  await toolchain.run('xcrun', [
    '--sdk',
    toolchain.sdk,
    'clang++',
    '-target',
    toolchain.target,
    '-dynamiclib',
    '-Wl,-undefined,dynamic_lookup',
    '-Wl,-install_name,@rpath/' + module + '.framework/' + module,
    '-L' + join(toolchain.sdkPath, 'usr/lib/swift'),
    '-L' + resolve(swift, '../../lib/swift', toolchain.sdk),
    ...inputs,
    '-framework',
    'Foundation',
    '-framework',
    'UIKit',
    '-o',
    binary,
  ])
  return { framework, exports: hostImports(binary) }
}

// the symbols a framework resolves from the executable at load
export function frameworkHostImports(framework: string) {
  return hostImports(join(framework, basename(framework, '.framework')))
}

function hostImports(binary: string) {
  const imports = execFileSync('xcrun', ['dyld_info', '-imports', binary], {
    encoding: 'utf8',
    maxBuffer: 4 * 1024 * 1024,
  })
  return [...imports.matchAll(/(\S+) +\(from <flat-namespace>\)/g)].map(
    ([, name]) => name,
  )
}

export function checkDeferredFrameworkBindings(
  host: string,
  frameworks: readonly string[],
) {
  if (!frameworks.length) return
  const exportTable = execFileSync('xcrun', ['dyld_info', '-exports', host], {
    encoding: 'utf8',
    maxBuffer: 4 * 1024 * 1024,
  })
  const exports = new Set(
    [...exportTable.matchAll(/^\s*0x[\da-f]+\s+(\S+)/gim)].map(([, name]) => name),
  )
  for (const framework of frameworks) {
    const name = basename(framework, '.framework')
    const missing = hostImports(join(framework, name)).filter(
      (symbol) => !exports.has(symbol),
    )
    if (missing.length)
      throw new Error(name + ' requires missing host symbols: ' + missing.join(', '))
  }
}
