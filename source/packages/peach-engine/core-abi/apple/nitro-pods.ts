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
  execFileSync('tar', ['-xzf', archive, '-C', staging, '--strip-components=1'], {
    windowsHide: true,
  })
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

type PodInputs = {
  includes: string[]
  sources: { file: string; flags: string[] }[]
  linkFlags: Set<string>
}

// a pod's sources with its spec's flags and a `<Module/Header.h>` include root
function addPod(spec: PodSpec, root: string, include: string, inputs: PodInputs) {
  const excluded = expand(root, list(spec.exclude_files))
  const files = [...expand(root, list(spec.source_files))].filter(
    (file) => !excluded.has(file),
  )
  const module = spec.module_name ?? spec.header_dir ?? spec.name.split('/')[0]!
  const headers = join(include, module)
  if (!existsSync(include)) {
    const staging = include + '.partial'
    rmSync(staging, { recursive: true, force: true })
    mkdirSync(join(staging, module), { recursive: true })
    for (const file of files.filter((file) => /\.(?:h|hpp)$/.test(file)))
      symlinkSync(join(root, file), join(staging, module, basename(file)))
    renameSync(staging, include)
  }
  inputs.includes.push(include)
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
    inputs.sources.push({
      file: join(root, file),
      flags: ['-x', 'assembler-with-cpp', ...searchPaths],
    })
  for (const file of files.filter((file) => /\.(?:c|cc|cpp|m|mm)$/.test(file)))
    inputs.sources.push({
      file: join(root, file),
      flags: [
        ...flags,
        (arcFiles ? arcFiles.has(file) : arc !== false) ? '-fobjc-arc' : '-fno-objc-arc',
      ],
    })
  for (const library of list(spec.libraries)) inputs.linkFlags.add('-l' + library)
  for (const framework of list(spec.frameworks))
    inputs.linkFlags.add('-framework ' + framework)
  if (files.some((file) => file.endsWith('.swift')))
    throw new Error(`${spec.name} has Swift sources, which One does not compile yet`)
}

// the literal attributes of a package's own podspec, outside its new architecture
// branch. a podspec that always installs the new architecture's dependencies builds only
// with react native's codegen, which One does not run, so it has no spec here
function localSpec(root: string): PodSpec {
  const podspec = readdirSync(root).find((file) => file.endsWith('.podspec'))
  if (!podspec) throw new Error('no podspec in ' + root)
  const text = readFileSync(join(root, podspec), 'utf8').replace(
    /^\s*if\s+(?:fabric_enabled|new_arch_enabled|ENV\[['"]RCT_NEW_ARCH_ENABLED['"]\][^\n]*)\n[\s\S]*?^\s*(?:else|end)\s*$/m,
    '',
  )
  const values = (key: string) =>
    [
      ...text.matchAll(
        new RegExp(
          `(?<![\\w.])\\w+(?:\\.ios)?\\.${key}\\s*=\\s*(\\[[^\\]]*\\]|"[^"]*"|'[^']*')`,
          'g',
        ),
      ),
    ].flatMap(([, value = '']) =>
      [...value.matchAll(/["']([^"']+)["']/g)].map(([, item = '']) => item),
    )
  return {
    name: basename(podspec, '.podspec'),
    version: '0',
    source: {},
    source_files: values('source_files'),
    exclude_files: values('exclude_files'),
    compiler_flags: values('compiler_flags'),
    frameworks: values('frameworks'),
    libraries: values('libraries'),
  }
}

// each pod a Nitro package's podspec names, with the pods those depend on, and the
// react native libraries an app imports, compiled from their own podspecs
export async function podInputs(
  roots: readonly string[],
  libraries: readonly string[] = [],
  work = '',
) {
  const cache = join(process.env.ONE_HOME || join(homedir(), '.one'), 'native/pods')
  const inputs: PodInputs = { includes: [], sources: [], linkFlags: new Set() }
  const compiled = libraries.map((root) => ({ root, spec: localSpec(root) }))
  const pending = [...roots, ...compiled.map(({ root }) => root)].flatMap(
    podspecDependencies,
  )
  for (const { root, spec } of compiled)
    addPod(spec, root, join(work, 'pods', spec.name), inputs)
  const seen = new Map<string, string>()
  for (const { name, version } of pending) {
    const pod = name.split('/')[0]!
    if (seen.get(pod) === version) continue
    if (seen.has(pod))
      throw new Error(`${pod} is required at ${seen.get(pod)} and ${version}`)
    seen.set(pod, version)
    const directory = join(cache, pod, version)
    const spec = await trunkSpec(pod, version, directory)
    addPod(spec, await podSource(spec, directory), join(directory, 'include'), inputs)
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
    includes: inputs.includes,
    sources: inputs.sources,
    linkFlags: [...inputs.linkFlags].flatMap((flag) => flag.split(' ')),
  }
}
