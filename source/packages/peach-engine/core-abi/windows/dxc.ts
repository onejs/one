import { copyFileSync, existsSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { installVerifiedTarball } from '../../../one-native-engine/src/verifiedDownload'
import { extractZip, readZipFile, zipEntryNames } from '../build/zip'

const digest = '9ad895a6b039e3a8f8c22a1009f866800b840a74b50db9218d13319e215ea8a4'
const release =
  'https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2505.1/dxc_2025_07_14.zip'

const runtimeLibraries = ['dxcompiler.dll', 'dxil.dll']
const licenses = ['LICENSE-LLVM.txt', 'LICENSE-MIT.txt', 'LICENSE-MS.txt']

export async function windowsDxcRoot(output: string) {
  const root = join(output, 'dxc', digest)
  const installedMarker = 'lib/x64/dxcompiler.lib'
  if (!existsSync(join(root, installedMarker))) {
    await installVerifiedTarball({
      url: release,
      label: 'Windows DXC',
      destDir: root,
      installedMarker,
      digest: { algorithm: 'sha256', encoding: 'hex', value: digest },
      async extractZip(file, directory) {
        using archive = readZipFile(file)
        extractZip(archive, directory, [
          installedMarker,
          ...runtimeLibraries.map((name) => 'bin/x64/' + name),
          ...licenses,
          ...zipEntryNames(archive).filter((name) => name.startsWith('inc/')),
        ])
      },
    })
  }
  return root
}

export function buildDawnWithDxc(
  skia: string,
  libraries: string,
  root: string,
  build: () => void,
) {
  const file = join(skia, 'third_party/externals/dawn/third_party/CMakeLists.txt')
  const original = readFileSync(file, 'utf8')
  const dxc = root.replaceAll('\\', '/')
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
  for (const name of runtimeLibraries)
    copyFileSync(join(root, 'bin/x64', name), join(host, name))
  for (const name of licenses) copyFileSync(join(root, name), join(host, 'DXC-' + name))
}
