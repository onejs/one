import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
  symlinkSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { basename, dirname, join } from 'node:path'
import { downloadToFile } from '../../../one-native-engine/src/verifiedDownload'

// pods React Native or Nitro provide; a Nitro package's other pods compile from source
const hostPods =
  /^(?:React(?:-.+)?|ReactCommon(?:\/.+)?|RCT-.+|RCTRequired|RCTTypeSafety|FBLazyVector|Yoga|hermes-engine|NitroModules|glog|boost|DoubleConversion|fmt|SocketRocket|fast_float|RNWorklets)$/

type PodSpec = {
  name: string
  version: string
  module_name?: string
  header_dir?: string
  source: { git?: string; tag?: string; http?: string }
  source_files?: string | string[]
  exclude_files?: string | string[]
  compiler_flags?: string | string[]
  requires_arc?: boolean | string | string[]
  libraries?: string | string[]
  frameworks?: string | string[]
  dependencies?: Record<string, string[]>
  pod_target_xcconfig?: Record<string, unknown>
  ios?: Omit<PodSpec, 'name' | 'version' | 'source' | 'ios'>
}

const list = (value: string | string[] | undefined) =>
  value === undefined ? [] : Array.isArray(value) ? value : [value]

// the `s.dependency 'Name', 'version'` lines of a package's podspec
export function podspecDependencies(root: string) {
  const podspec = readdirSync(root).find((file) => file.endsWith('.podspec'))
  if (!podspec) return []
  const text = readFileSync(join(root, podspec), 'utf8')
  return [
    ...text.matchAll(/\.dependency\s+['"]([^'"]+)['"](?:\s*,\s*['"]([^'"]+)['"])?/g),
  ].flatMap(([, name, version]) => {
    if (!name || hostPods.test(name)) return []
    if (!version || !/^\d+(?:\.\d+)*$/.test(version))
      throw new Error(
        `${join(root, podspec)} depends on ${name} ${version ?? ''} without an exact version`,
      )
    return [{ name, version }]
  })
}

async function trunkSpec(name: string, version: string, directory: string) {
  const file = join(directory, 'spec.json')
  if (!existsSync(file)) {
    const shard = createHash('md5').update(name).digest('hex').slice(0, 3).split('')
    await downloadToFile(
      `https://cdn.cocoapods.org/Specs/${shard.join('/')}/${name}/${version}/${name}.podspec.json`,
      file,
    )
  }
  const spec: PodSpec = JSON.parse(readFileSync(file, 'utf8'))
  const ios = spec.ios ?? {}
  // the ios attributes add to the shared ones, as cocoapods merges them
  const merge = (key: 'source_files' | 'compiler_flags' | 'libraries' | 'frameworks') => [
    ...list(spec[key]),
    ...list(ios[key]),
  ]
  return {
    ...spec,
    ...ios,
    source_files: merge('source_files'),
    compiler_flags: merge('compiler_flags'),
    libraries: merge('libraries'),
    frameworks: merge('frameworks'),
  }
}

async function podSource(spec: PodSpec, directory: string) {
  const source = join(directory, 'source')
  if (existsSync(source)) return source
  const github = /^https:\/\/github\.com\/([^/]+\/[^/]+?)(?:\.git)?$/.exec(
    spec.source.git ?? '',
  )
  const url =
    github && spec.source.tag
      ? `https://codeload.github.com/${github[1]}/tar.gz/refs/tags/${spec.source.tag}`
      : spec.source.http
  if (!url || !/\.(?:tar\.gz|tgz)$|\/tar\.gz\//.test(url))
    throw new Error(`${spec.name} ${spec.version} has no GitHub tag or tarball source`)
  const archive = join(directory, 'source.tgz')
  await downloadToFile(url, archive)
  const staging = source + '.partial'
  rmSync(staging, { recursive: true, force: true })
  mkdirSync(staging)
  execFileSync('tar', ['-xzf', archive, '-C', staging, '--strip-components=1'])
  renameSync(staging, source)
  rmSync(archive)
  return source
}

// a directory names its own source files, as cocoapods expands it
function expand(root: string, patterns: string[]) {
  return new Set(
    patterns.flatMap((pattern) =>
      existsSync(join(root, pattern)) && statSync(join(root, pattern)).isDirectory()
        ? [
            ...new Bun.Glob(
              pattern + '/*.{h,hpp,hh,m,mm,c,cc,cxx,cpp,swift,s,S}',
            ).scanSync({
              cwd: root,
            }),
          ]
        : [...new Bun.Glob(pattern).scanSync({ cwd: root })],
    ),
  )
}

// each pod a Nitro package's podspec names, with the pods those depend on, as
// sources with their spec's flags and a `<Module/Header.h>` include root
export async function nitroPodInputs(roots: readonly string[]) {
  const cache = join(process.env.ONE_HOME || join(homedir(), '.one'), 'native/pods')
  const includes: string[] = []
  const pending = roots.flatMap(podspecDependencies)
  const seen = new Map<string, string>()
  const sources: { file: string; flags: string[] }[] = []
  const linkFlags = new Set<string>()
  for (const { name, version } of pending) {
    const pod = name.split('/')[0]!
    if (seen.get(pod) === version) continue
    if (seen.has(pod))
      throw new Error(`${pod} is required at ${seen.get(pod)} and ${version}`)
    seen.set(pod, version)
    const directory = join(cache, pod, version)
    const spec = await trunkSpec(pod, version, directory)
    const root = await podSource(spec, directory)
    const excluded = expand(root, list(spec.exclude_files))
    const files = [...expand(root, list(spec.source_files))].filter(
      (file) => !excluded.has(file),
    )
    const include = join(directory, 'include')
    const module = spec.module_name ?? spec.header_dir ?? pod
    const headers = join(include, module)
    if (!existsSync(include)) {
      const staging = include + '.partial'
      rmSync(staging, { recursive: true, force: true })
      mkdirSync(join(staging, module), { recursive: true })
      for (const file of files.filter((file) => /\.(?:h|hpp)$/.test(file)))
        symlinkSync(join(root, file), join(staging, module, basename(file)))
      renameSync(staging, include)
    }
    includes.push(include)
    const arc = spec.requires_arc
    // cocoapods compiles every file with arc unless requires_arc limits it
    const arcFiles =
      arc === undefined || typeof arc === 'boolean' ? undefined : expand(root, list(arc))
    const config = spec.pod_target_xcconfig ?? {}
    const standard = config.CLANG_CXX_LANGUAGE_STANDARD
    const searchPaths = [
      '-I' + headers,
      ...[...new Set(files.map((file) => dirname(join(root, file))))].map(
        (directory) => '-I' + directory,
      ),
    ]
    const flags = [
      ...list(spec.compiler_flags).flatMap((flag) => flag.split(/\s+/)),
      ...(typeof standard === 'string' ? ['-std=' + standard] : []),
      ...searchPaths,
    ]
    for (const file of files.filter((file) => /\.[sS]$/.test(file)))
      sources.push({
        file: join(root, file),
        flags: ['-x', 'assembler-with-cpp', ...searchPaths],
      })
    for (const file of files.filter((file) => /\.(?:c|cc|cpp|m|mm)$/.test(file)))
      sources.push({
        file: join(root, file),
        flags: [
          ...flags,
          (arcFiles ? arcFiles.has(file) : arc !== false)
            ? '-fobjc-arc'
            : '-fno-objc-arc',
        ],
      })
    for (const library of list(spec.libraries)) linkFlags.add('-l' + library)
    for (const framework of list(spec.frameworks))
      linkFlags.add('-framework ' + framework)
    for (const [dependency, [range] = []] of Object.entries(spec.dependencies ?? {})) {
      if (hostPods.test(dependency)) continue
      if (!range || !/^\d+(?:\.\d+)*$/.test(range))
        throw new Error(
          `${pod} ${version} depends on ${dependency} without an exact version`,
        )
      pending.push({ name: dependency, version: range })
    }
  }
  return {
    includes,
    sources,
    linkFlags: [...linkFlags].flatMap((flag) => flag.split(' ')),
  }
}
