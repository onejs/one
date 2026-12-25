import { join } from 'node:path'

// each of these hands a path to a program that reads or writes `/`, or reads one it wrote
const posixPrograms = new Set([
  'one-runtime/src/web/native-paste.ts',
  'peach-engine/core-abi/android/gameLibraries.ts',
  'peach-engine/core-abi/android/native-sources.ts',
  'peach-engine/core-abi/android/package-apk.ts',
  'peach-engine/core-abi/android/wsl.ts',
  'peach-engine/core-abi/build/store.ts',
  'peach-engine/core-abi/closure/nativeSkia.ts',
  'peach-engine/core-abi/closure/objectCompiler.ts',
  'peach-engine/core-abi/windows/dxc.ts',
  'peachsim/src/native-app-identity.ts',
  'peachsim/src/xcode-target-members.ts',
])

// each of these compares host paths with host paths alone
const hostPrograms = new Set([
  'peach-engine/core-abi/build/zip.ts',
  'peach-engine/core-abi/closure/build.ts',
  'peach-engine/core-abi/closure/wasmSkia.ts',
  'peachsim/scripts/compiler-config-inputs.ts',
  'peachsim/scripts/library-inputs.ts',
  'peachsim/scripts/proof-resolution-inputs.ts',
  'scripts/ops/one-v3-release/rehearsal-receipt.ts',
])

const nodePath = /^import (?:type )?(\* as \w+|\w+|\{[^}]*\}) from 'node:path'$/gm
const readsModuleIds =
  /\b(?:CompilerPlugin|NativeAotGraph|NativeAotModule|createBunPlugin|createModuleResolver)\b|\/node_modules\/|\\\/node_modules\\\//

// what turns a Windows path around where it is read, or makes one a module id is held against;
// `file` is below source/packages, or below source for the scripts
export function hostPathFailures(file: string, source: string) {
  if (file.startsWith('one-host-paths/')) return []
  const failures: string[] = []
  const fail = (index: number, reason: string) =>
    failures.push(`${file}:${source.slice(0, index).split('\n').length} ${reason}`)
  const separators = source.search(/\bposixSeparators\b/)
  if (separators !== -1 && !posixPrograms.has(file))
    fail(separators, 'posixSeparators: take the path from @one/host-paths/path instead')
  for (const { 1: clause = '', index } of source.matchAll(nodePath)) {
    const names = new Set(clause.match(/\w+/g))
    const whole = !clause.startsWith('{')
    const readsSeparator = whole
      ? source.includes(`${clause.split(' ').at(-1)}.sep`)
      : names.has('sep')
    if (readsSeparator && !hostPrograms.has(file))
      fail(index, "sep: a module path has '/' between its folders on every host")
    if (
      !file.startsWith('scripts/') &&
      !hostPrograms.has(file) &&
      (whole || ['join', 'resolve', 'relative'].some((name) => names.has(name))) &&
      readsModuleIds.test(source)
    )
      fail(index, 'node:path beside module ids: import from @one/host-paths/path')
  }
  return failures
}

export async function checkHostPaths(repo: string) {
  const failures: string[] = []
  for (const [folder, prefix] of [
    ['source/packages', ''],
    ['source/scripts', 'scripts/'],
  ] as const) {
    const cwd = join(repo, folder)
    const files = [...new Bun.Glob('**/*.{ts,tsx}').scanSync({ cwd })]
      .map((file) => file.replaceAll('\\', '/'))
      .filter((file) => !/(?:^|\/)node_modules\/|\.(?:test|d)\.tsx?$/.test(file))
      .sort()
    if (!files.length) throw new Error(`no source found below ${cwd}`)
    const found = await Promise.all(
      files.map(async (file) =>
        hostPathFailures(prefix + file, await Bun.file(join(cwd, file)).text()),
      ),
    )
    failures.push(...found.flat())
  }
  return failures
}
