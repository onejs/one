import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { join } from 'node:path'
import { posixSeparators } from '@one/bundler/host-paths'
import { removeRetrying, renameRetrying } from '@one/bundler/host-files'

const digest = '9ad895a6b039e3a8f8c22a1009f866800b840a74b50db9218d13319e215ea8a4'
const release =
  'https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2505.1/dxc_2025_07_14.zip'

export async function windowsDxcRoot(output: string) {
  const cache = join(output, 'dxc')
  const root = join(cache, digest)
  if (existsSync(root)) return root
  mkdirSync(cache, { recursive: true })
  const staging = mkdtempSync(join(cache, 'download-'))
  try {
    const response = await fetch(release)
    if (!response.ok) throw new Error(`DXC download returned ${response.status}`)
    const bytes = Buffer.from(await response.arrayBuffer())
    if (createHash('sha256').update(bytes).digest('hex') !== digest)
      throw new Error('Windows DXC archive digest did not match')
    const archive = join(staging, 'dxc.zip')
    const contents = join(staging, 'contents')
    mkdirSync(contents)
    writeFileSync(archive, bytes)
    execFileSync('tar.exe', ['-xf', archive, '-C', contents], {
      stdio: 'inherit',
      windowsHide: true,
    })
    try {
      await renameRetrying(contents, root)
    } catch (error) {
      if (!existsSync(root)) throw error
    }
    return root
  } finally {
    await removeRetrying(staging, { recursive: true, force: true })
  }
}

export function buildDawnWithDxc(
  skia: string,
  libraries: string,
  root: string,
  build: () => void,
) {
  const file = join(skia, 'third_party/externals/dawn/third_party/CMakeLists.txt')
  const original = readFileSync(file, 'utf8')
  const dxc = posixSeparators(root)
  const block = /if \(DAWN_USE_BUILT_DXC\)\r?\n    AddSubdirectoryDXC\(\)\r?\nendif\(\)/
  if (!block.test(original)) throw new Error('Could not locate Dawn’s DXC target')
  const configured =
    'set(DAWN_USE_BUILT_DXC ON CACHE BOOL "" FORCE)\n' +
    original.replace(
      block,
      () => `add_library(dxcompiler SHARED IMPORTED GLOBAL)
set_target_properties(dxcompiler PROPERTIES
    IMPORTED_IMPLIB "${dxc}/lib/x64/dxcompiler.lib"
    IMPORTED_LOCATION "${dxc}/bin/x64/dxcompiler.dll"
    INTERFACE_INCLUDE_DIRECTORIES "${dxc}/inc")
add_custom_target(copy_dxil_dll
    COMMAND \${CMAKE_COMMAND} -E copy_if_different
        "${dxc}/bin/x64/dxil.dll" "\${CMAKE_BINARY_DIR}/dxil.dll")`,
    )
  const receipt = join(libraries, 'dawn-dxc')
  if (!existsSync(receipt) || readFileSync(receipt, 'utf8') !== digest)
    rmSync(join(libraries, 'dawn_combined.lib'), { force: true })
  writeFileSync(file, configured)
  try {
    build()
    writeFileSync(receipt, digest)
  } finally {
    writeFileSync(file, original)
  }
}

export function installWindowsDxc(root: string, host: string) {
  for (const name of ['dxcompiler.dll', 'dxil.dll'])
    copyFileSync(join(root, 'bin/x64', name), join(host, name))
  for (const name of ['LICENSE-LLVM.txt', 'LICENSE-MIT.txt', 'LICENSE-MS.txt'])
    copyFileSync(join(root, name), join(host, 'DXC-' + name))
}
