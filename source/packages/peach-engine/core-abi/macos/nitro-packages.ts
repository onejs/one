import { execFile, execFileSync } from 'node:child_process'
import { copyFileSync, cpSync, existsSync, mkdirSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { promisify } from 'node:util'
import {
  linkedNitroVersion,
  nitroHybrids,
  requireNitroGenerator,
} from '../../../one-native-engine/src/serviceGraph'
import { createObjectCompiler } from '../closure/objectCompiler'
import { appleNitroCppInputs, type appleNitroModules } from '../native/nitro-build'

export function stageMacNitroHeaders(repo: string, output: string, kit: string) {
  cpSync(join(output, 'nitro-include/NitroModules'), join(kit, 'NitroModules'), {
    recursive: true,
    dereference: true,
  })
  const jsi = join(repo, 'node_modules/react-native/ReactCommon/jsi/jsi')
  const target = join(kit, 'jsi')
  mkdirSync(target, { recursive: true })
  for (const file of readdirSync(jsi)) {
    if (file.endsWith('.h')) copyFileSync(join(jsi, file), join(target, file))
  }
  cpSync(join(import.meta.dirname, '../native/jsi/one'), join(kit, 'one'), {
    recursive: true,
  })
}

export async function compileMacNitroPackages(
  roots: ReturnType<typeof appleNitroModules>,
  project: string,
  output: string,
  kit: string,
  sdk: string,
  deploymentTarget: string,
) {
  if (!roots.size) return []
  if (!existsSync(join(kit, 'NitroModules/HybridObject.hpp')))
    throw new Error('The One macOS runtime must include the Nitro C++ compile kit')
  const compiler = execFileSync('xcrun', ['--sdk', 'macosx', '-f', 'clang++'], {
    encoding: 'utf8',
  }).trim()
  const version = execFileSync(compiler, ['--version'], { encoding: 'utf8' })
  const exec = promisify(execFile)
  const run = async (command: string, args: string[]) => {
    await exec(command, args)
  }
  const inputs: string[] = []
  const nitroVersion = linkedNitroVersion(kit)
  for (const [root, options] of roots) {
    if (options.checkGenerator) requireNitroGenerator(root, nitroVersion)
    const swift = nitroHybrids(root, 'apple').find(({ language }) => language !== 'c++')
    if (swift)
      throw new Error(
        `${root} implements ${swift.name} in Swift; macOS builds compile C++ Nitro hybrid objects`,
      )
    const { module, sources, includes, linkFlags } = appleNitroCppInputs(root)
    const work = join(output, 'app-native', module)
    mkdirSync(work, { recursive: true })
    const compile = createObjectCompiler({
      output: work,
      repo: project,
      mode: 'macosx',
      compiler,
      version,
      run,
    })
    const flags = [
      '-target',
      'arm64-apple-macos' + deploymentTarget,
      '-isysroot',
      sdk,
      '-std=c++20',
      '-O2',
      '-DNDEBUG',
      '-fobjc-arc',
      ...[kit, join(kit, 'NitroModules'), ...includes].map((path) => '-I' + path),
    ]
    const objects = await Promise.all(
      sources.map(async (source, index) => {
        const object = join(work, index + '.o')
        await compile(source, object, flags, [])
        return object
      }),
    )
    inputs.push(...objects, ...linkFlags)
  }
  return inputs
}
