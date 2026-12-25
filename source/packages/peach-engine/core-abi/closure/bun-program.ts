import { execFileSync, spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  closeSync,
  constants,
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  openSync,
  readFileSync,
  readdirSync,
  renameSync,
  rmSync,
  writeFileSync,
  writeSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { dirname, isAbsolute, join, relative, resolve } from 'node:path'
import { jsonArray, jsonCount, jsonObject, jsonString } from '@one/native-engine/json'
import {
  formatAotCoverage,
  readAotCoverage,
} from '../../../one-native-engine/src/aotCoverage'
import { compiledProgramRange } from '../../../one-native-engine/src/machO'
import { appleTarget, type AppleSDK } from '../apple/link'
import { type BunCompiler, type BunEnvironment, hostBunCompiler } from './bun-compiler'

const PAGE = 0x4000
const MAGIC = Buffer.from('BUNAOT01')
type BunProgramSymbol = { offset: number; name: string }
const isProgramSymbol = (value: unknown): value is BunProgramSymbol =>
  jsonObject(value) && jsonCount(value.offset) && jsonString(value.name)

function readProgramSymbols(value: unknown) {
  if (
    !jsonObject(value) ||
    !jsonString(value.programSha256) ||
    !jsonArray(value.entries, isProgramSymbol)
  )
    throw new Error('Invalid Bun program symbol receipt')
  return value.entries
}

function macho(path: string) {
  const bytes = readFileSync(path)
  if (bytes.readUInt32LE(0) !== 0xfeedfacf || bytes.readUInt32LE(4) !== 0x100000c)
    throw new Error('Bun program needs an arm64 Mach-O executable')
  const commands: { type: number; at: number; size: number }[] = []
  const end = 32 + bytes.readUInt32LE(20)
  let at = 32
  for (let count = bytes.readUInt32LE(16); count; count--) {
    const type = bytes.readUInt32LE(at),
      size = bytes.readUInt32LE(at + 4)
    if (size < 8 || at + size > end || end > bytes.length)
      throw new Error('invalid Mach-O command bounds')
    commands.push({ type, at, size })
    at += size
  }
  if (at !== end) throw new Error('invalid Mach-O command table')
  const uuid = commands.find((command) => command.type === 0x1b)
  if (!uuid || uuid.size !== 24) throw new Error('Mach-O executable needs LC_UUID')
  const text = commands.find(
    (command) =>
      command.type === 0x19 &&
      bytes.toString('ascii', command.at + 8, command.at + 14) === '__TEXT',
  )
  if (!text) throw new Error('Mach-O executable needs __TEXT')
  const baseAddress = Number(bytes.readBigUInt64LE(text.at + 24))
  const section = (segment: string, name: string) => {
    const string = (at: number) => {
      const value = bytes.subarray(at, at + 16),
        end = value.indexOf(0)
      return value.toString('utf8', 0, end < 0 ? value.length : end)
    }
    for (const command of commands) {
      if (command.type !== 0x19 || string(command.at + 8) !== segment) continue
      const count = bytes.readUInt32LE(command.at + 64)
      if (72 + count * 80 > command.size) throw new Error('invalid Mach-O section table')
      for (let index = 0; index < count; index++) {
        const at = command.at + 72 + index * 80
        if (string(at) !== name) continue
        const address = Number(bytes.readBigUInt64LE(at + 32)),
          size = Number(bytes.readBigUInt64LE(at + 40)),
          offset = bytes.readUInt32LE(at + 48)
        if (!Number.isSafeInteger(size) || offset + size > bytes.length)
          throw new Error('invalid Mach-O section bounds')
        return { address, offset, size }
      }
    }
    throw new Error(`Mach-O executable needs ${segment},${name}`)
  }
  return { bytes, commands, uuid: uuid.at + 8, baseAddress, section }
}

function imageHeader(bytes: Buffer, offset = 0, size = bytes.length) {
  for (let at = offset; at + 32 <= offset + size; at += PAGE)
    if (bytes.subarray(at, at + MAGIC.length).equals(MAGIC)) return at
  throw new Error('Bun program has no image header')
}

function writeImageBytes(file: string, offset: number, bytes: Buffer) {
  const descriptor = openSync(file, 'r+')
  try {
    if (writeSync(descriptor, bytes, 0, bytes.length, offset) !== bytes.length)
      throw new Error(`incomplete Bun image stamp: ${file}`)
  } finally {
    closeSync(descriptor)
  }
}

export function readEmbeddedBunProgram(executable: string) {
  const image = macho(executable)
  const { offset, size } = image.section('__TEXT', '__bun')
  return image.bytes.subarray(offset, offset + size)
}

const compilerVariables = {
  NODE_ENV: 'production',
  BUN_AOT_REPLACE_WRITTEN: '1',
} as const

const hostEnvironment = () => ({ ...process.env, ...compilerVariables })

function runBunCommand(
  command: string,
  args: string[],
  report?: string,
  environment: BunEnvironment = hostEnvironment(),
) {
  const child = spawnSync(command, args, {
    env: environment,
    windowsHide: true,
    stdio: report ? 'pipe' : ['ignore', process.stderr, process.stderr],
    encoding: 'utf8',
    maxBuffer: 128 * 1024 * 1024,
  })
  if (report) writeFileSync(report, (child.stdout ?? '') + (child.stderr ?? ''))
  if (child.error) throw child.error
  if (child.status !== 0) {
    if (report) {
      const stderr = (child.stderr ?? '').trim()
      const stdout = (child.stdout ?? '').trim()
      if (stderr) process.stderr.write(stderr.slice(-8192) + '\n')
      if (stdout) process.stderr.write(stdout.slice(-4096) + '\n')
    }
    throw new Error(
      `${command} exited ${child.status}${report ? ` (report: ${report})` : ''}`,
    )
  }
}

function runBunCommandAsync(
  command: string,
  args: string[],
  report?: string,
  environment: BunEnvironment = hostEnvironment(),
) {
  return new Promise<void>((resolvePromise, rejectPromise) => {
    const child = spawn(command, args, {
      env: environment,
      windowsHide: true,
      stdio: report
        ? ['ignore', 'pipe', 'pipe']
        : ['ignore', process.stderr, process.stderr],
    })
    const stdoutChunks: Buffer[] = []
    const stderrChunks: Buffer[] = []
    if (report) {
      child.stdout?.on('data', (chunk: Buffer) => stdoutChunks.push(chunk))
      child.stderr?.on('data', (chunk: Buffer) => stderrChunks.push(chunk))
    }
    child.once('error', rejectPromise)
    child.once('exit', (status, signal) => {
      const stdout = report ? Buffer.concat(stdoutChunks).toString('utf8') : ''
      const stderr = report ? Buffer.concat(stderrChunks).toString('utf8') : ''
      if (report) writeFileSync(report, stdout + stderr)
      if (status === 0) {
        resolvePromise()
        return
      }
      if (report) {
        const trimmedStderr = stderr.trim()
        const trimmedStdout = stdout.trim()
        if (trimmedStderr) process.stderr.write(trimmedStderr.slice(-8192) + '\n')
        if (trimmedStdout) process.stderr.write(trimmedStdout.slice(-4096) + '\n')
      }
      rejectPromise(
        new Error(
          `${command} exited ${status ?? signal}${report ? ` (report: ${report})` : ''}`,
        ),
      )
    })
  })
}

function bunProgramHostCacheRoot() {
  const buildersRoot =
    process.env.CONTRAST_BUILDERS_ROOT?.trim() || join(homedir(), 'builders')
  return join(buildersRoot, 'cache', 'bun-aot-programs')
}

function sha256File(path: string) {
  return createHash('sha256').update(readFileSync(path)).digest('hex')
}

function publishDirectoryAtomically(
  parentDir: string,
  targetDir: string,
  populate: (stageDir: string) => void,
) {
  mkdirSync(parentDir, { recursive: true })
  const stage = mkdtempSync(join(parentDir, '.stage-'))
  try {
    populate(stage)
    try {
      renameSync(stage, targetDir)
    } catch (error) {
      if (!existsSync(targetDir)) throw error
    }
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}

function relativeInsideOrSame(root: string, target: string): string | undefined {
  const rel = relative(root, target)
  if (rel === '..' || rel.startsWith('../') || rel.startsWith('..\\') || isAbsolute(rel))
    return undefined
  return rel
}

function createBunStamper({
  work,
  compiler,
  template,
  compiled,
  aot,
  symbols,
}: {
  work: string
  compiler: string
  template: string
  compiled: string
  aot: boolean
  symbols?: BunProgramSymbol[]
}) {
  return (binary: string) => {
    if (!aot) return
    const app = macho(binary),
      base = macho(template)
    const identityTemplate = join(work, 'identity-template', 'PeachCoreHost')
    mkdirSync(join(work, 'identity-template'), { recursive: true })
    copyFileSync(template, identityTemplate, constants.COPYFILE_FICLONE)
    writeImageBytes(
      identityTemplate,
      base.uuid,
      app.bytes.subarray(app.uuid, app.uuid + 16),
    )
    const identity = join(work, 'identity.js')
    writeFileSync(identity, '0\n')
    // runner-toolchain-platform: darwin
    runBunCommand('codesign', ['--force', '--sign', '-', identityTemplate])
    runBunCommand(compiler, [
      'compile',
      identity,
      '--no-script',
      '--production',
      '--no-compile-autoload-dotenv',
      '--no-compile-autoload-bunfig',
      '--aot-huge-heap',
      '--compile-executable-path=' + identityTemplate,
      '--outfile=' + compiled,
    ])
    const image = macho(compiled),
      refSection = compiledProgramRange(image.bytes),
      reference = image.bytes.subarray(
        refSection.offset,
        refSection.offset + refSection.size,
      ),
      referenceAt = imageHeader(reference)
    if (
      !reference
        .subarray(referenceAt + 16, referenceAt + 32)
        .equals(app.bytes.subarray(app.uuid, app.uuid + 16))
    )
      throw new Error('Bun program identity differs from the app UUID')
    const section = app.section('__TEXT', '__bun'),
      at = imageHeader(app.bytes, section.offset, section.size)
    writeImageBytes(binary, at + 8, reference.subarray(referenceAt + 8, referenceAt + 32))
    if (symbols) {
      const offset = section.address - app.baseAddress
      return {
        end: offset + section.size,
        entries: symbols.map((entry) => ({
          offset: offset + entry.offset,
          name: entry.name,
        })),
      }
    }
  }
}

type CompileBunProgramOptions = {
  compiler: BunCompiler
  entry: string
  workerEntries?: readonly string[]
  aot: boolean
  // leaves out the engine features the program never uses; needs a trimmable template
  trim?: boolean
  keepNames?: boolean
  tsconfig?: string
  define: Record<string, string>
  template: string
  outfile: string
  work: string
}

function bunCompileInvocation({
  compiler: { command, path, environment },
  entry,
  workerEntries = [],
  aot,
  trim = false,
  keepNames = false,
  tsconfig,
  define,
  template,
  outfile,
  work,
}: CompileBunProgramOptions) {
  const report = join(work, 'aot-report.log')
  const [executable, ...prefix] = command
  const args = [
    ...prefix,
    'compile',
    path(entry),
    ...workerEntries.map(path),
    ...(aot ? ['--no-script'] : ['--no-aot']),
    ...(trim ? ['--trim'] : []),
    ...(keepNames
      ? [
          '--minify-whitespace',
          '--minify-syntax',
          '--keep-names',
          '--define=process.env.NODE_ENV="production"',
        ]
      : ['--production']),
    '--no-compile-autoload-dotenv',
    '--no-compile-autoload-bunfig',
    ...(aot
      ? ['--explain=json', '--metafile=' + path(join(work, 'aot-metafile.json'))]
      : []),
    ...(aot ? ['--aot-symbols'] : []),
    ...(tsconfig ? ['--tsconfig-override=' + path(tsconfig)] : []),
    ...Object.entries(define).map(([key, value]) => `--define=${key}=${value}`),
    ...(aot ? ['--aot-huge-heap'] : []),
    '--compile-executable-path=' + path(template),
    '--outfile=' + path(outfile),
  ]
  return {
    executable,
    args,
    report,
    environment: environment(process.env, compilerVariables),
  }
}

function recordAotCoverage(work: string, report: string, aot: boolean) {
  if (!aot) return
  const coverage = readAotCoverage(readFileSync(report, 'utf8'))
  writeFileSync(join(work, 'aot-coverage.json'), JSON.stringify(coverage))
  console.log(formatAotCoverage(coverage))
}

// an AoT image names the os, architecture and runtime it was written for, so `compiler` runs
// the target runtime's own bun, under an emulator or in a Linux system when the build host differs.
export function compileBunProgram(options: CompileBunProgramOptions) {
  const { executable, args, report, environment } = bunCompileInvocation(options)
  runBunCommand(executable, args, report, environment)
  recordAotCoverage(options.work, report, options.aot)
}

export async function compileBunProgramAsync(options: CompileBunProgramOptions) {
  const { executable, args, report, environment } = bunCompileInvocation(options)
  await runBunCommandAsync(executable, args, report, environment)
  recordAotCoverage(options.work, report, options.aot)
}

// reuses a previously compiled Bun AoT program and host template, re-stamping only the new binary's uuid.
export function reuseBunProgram({
  work,
  compiler,
  aot,
  symbols,
}: {
  work: string
  compiler: string
  aot: boolean
  symbols?: BunProgramSymbol[]
}) {
  const program = join(work, 'program')
  const template = join(work, 'template', 'PeachCoreHost')
  const compiled = join(work, 'compiled', 'PeachCoreHost')
  if (!existsSync(program))
    throw new Error(`staged Bun program missing: ${program} (run a full build first)`)
  if (aot && !existsSync(template))
    throw new Error(`staged Bun template missing: ${template} (run a full build first)`)
  mkdirSync(join(work, 'compiled'), { recursive: true })
  return {
    program,
    stamp: createBunStamper({ work, compiler, template, compiled, aot, symbols }),
  }
}

export type PrepareBunProgramOptions = {
  engineObject: string
  compiler: string
  sdk: AppleSDK
  entry: string
  work: string
  define: Record<string, string>
  tsconfig?: string
  aot: boolean
  // production minus identifier minification: samples, lldb and stacks name the app's functions
  keepNames?: boolean
  workerEntries?: readonly string[]
  cacheSources?: string
  sdkPath?: string
}

function ensureBunTemplate({
  engineObject,
  sdk,
  work,
  sdkPath,
}: Pick<PrepareBunProgramOptions, 'engineObject' | 'sdk' | 'work' | 'sdkPath'>) {
  const template = join(work, 'template', 'PeachCoreHost')
  mkdirSync(join(work, 'template'), { recursive: true })
  mkdirSync(join(work, 'compiled'), { recursive: true })
  const stub = join(work, 'template.c')
  const stubSource = 'int main(void) { return 0; }\n'
  const templateKey = createHash('sha256')
    .update(
      JSON.stringify([
        sdk,
        sha256File(engineObject),
        stubSource,
        sdkPath && readFileSync(join(sdkPath, 'SDKSettings.json'), 'utf8'),
        'signed-template',
      ]),
    )
    .digest('hex')
  const templateReceipt = template + '.inputs'
  if (
    existsSync(template) &&
    existsSync(templateReceipt) &&
    readFileSync(templateReceipt, 'utf8') === templateKey
  ) {
    return { template, templateKey }
  }
  const templatesRoot = join(bunProgramHostCacheRoot(), 'templates')
  const cachedDir = join(templatesRoot, templateKey)
  const cachedTemplate = join(cachedDir, 'PeachCoreHost')
  const cachedSha = join(cachedDir, 'sha256')
  if (existsSync(cachedTemplate) && existsSync(cachedSha)) {
    const expected = readFileSync(cachedSha, 'utf8').trim()
    if (expected && sha256File(cachedTemplate) === expected) {
      copyFileSync(cachedTemplate, template, constants.COPYFILE_FICLONE)
      writeFileSync(templateReceipt, templateKey)
      return { template, templateKey }
    }
  }
  rmSync(templateReceipt, { force: true })
  writeFileSync(stub, stubSource)
  // runner-toolchain-platform: darwin
  runBunCommand('xcrun', [
    '--sdk',
    sdk,
    'clang',
    stub,
    engineObject,
    '-lc++',
    '-framework',
    'CoreFoundation',
    '-target',
    appleTarget(sdk, sdk === 'macosx' ? '15.0' : '18.0'),
    '-o',
    template,
  ])
  const source = macho(template)
  const encryption = source.commands.find((command) => command.type === 0x2c)
  if (encryption) {
    const end = 32 + source.bytes.readUInt32LE(20)
    source.bytes.copyWithin(encryption.at, encryption.at + encryption.size, end)
    source.bytes.fill(0, end - encryption.size, end)
    source.bytes.writeUInt32LE(source.commands.length - 1, 16)
    source.bytes.writeUInt32LE(end - 32 - encryption.size, 20)
    writeFileSync(template, source.bytes)
  }
  // runner-toolchain-platform: darwin
  runBunCommand('codesign', ['--force', '--sign', '-', template])
  writeFileSync(templateReceipt, templateKey)
  const templateHash = sha256File(template)
  publishDirectoryAtomically(templatesRoot, cachedDir, (stage) => {
    copyFileSync(template, join(stage, 'PeachCoreHost'), constants.COPYFILE_FICLONE)
    writeFileSync(join(stage, 'sha256'), templateHash)
  })
  return { template, templateKey }
}

function computeProgramCacheKey({
  sdk,
  aot,
  keepNames,
  define,
  entry,
  workerEntries,
  tsconfig,
  cacheSources,
  compiler,
  templateKey,
}: {
  sdk: AppleSDK
  aot: boolean
  keepNames: boolean
  define: Record<string, string>
  entry: string
  workerEntries: readonly string[]
  tsconfig?: string
  cacheSources?: string
  compiler: string
  templateKey: string
}): { key: string; shareable: boolean } | undefined {
  if (!cacheSources) return undefined
  const resolvedEntry = resolve(entry)
  const aotRoot = dirname(resolvedEntry)
  const resolvedWorkers = workerEntries.map((file) => resolve(file))
  const resolvedTsconfig = tsconfig ? resolve(tsconfig) : undefined
  const resolvedSources = resolve(cacheSources)
  const fileSet = new Set<string>([
    resolvedEntry,
    ...resolvedWorkers,
    ...(resolvedTsconfig ? [resolvedTsconfig] : []),
  ])
  for (const file of readdirSync(resolvedSources, {
    recursive: true,
    withFileTypes: true,
  })) {
    if (file.isFile()) fileSet.add(resolve(join(file.parentPath, file.name)))
  }
  const files = [...fileSet].sort()
  const shareable =
    relativeInsideOrSame(aotRoot, resolvedSources) !== undefined &&
    files.every((file) => relativeInsideOrSame(aotRoot, file) !== undefined)
  const sortedDefine = Object.entries(define).sort(([a], [b]) => a.localeCompare(b))
  const label = (file: string) =>
    shareable ? relativeInsideOrSame(aotRoot, file)! : file
  const key = createHash('sha256')
    .update(
      JSON.stringify([
        'bun-aot-program-v1',
        sdk,
        aot,
        keepNames,
        sortedDefine,
        label(resolvedEntry),
        resolvedWorkers.map(label),
        resolvedTsconfig ? label(resolvedTsconfig) : null,
        templateKey,
        ...(shareable ? [] : [process.cwd()]),
      ]),
    )
    .update(readFileSync(import.meta.path))
    .update(readFileSync(compiler))
    .update(JSON.stringify(files.map((file) => [label(file), sha256File(file)])))
    .digest('hex')
  return { key, shareable }
}

const optionalAotArtifacts = ['aot-coverage.json', 'aot-metafile.json'] as const

function restoreSharedProgram({
  programKey,
  work,
  program,
  programReceipt,
  symbolReceipt,
  aot,
  needsStamperSymbols,
  compiler,
}: {
  programKey: string
  work: string
  program: string
  programReceipt: string
  symbolReceipt: string
  aot: boolean
  needsStamperSymbols: boolean
  compiler: string
}) {
  const cachedDir = join(bunProgramHostCacheRoot(), 'programs', programKey)
  const manifestPath = join(cachedDir, 'manifest.json')
  const cachedProgram = join(cachedDir, 'program')
  if (!existsSync(manifestPath) || !existsSync(cachedProgram)) return undefined
  let manifest: unknown
  try {
    manifest = JSON.parse(readFileSync(manifestPath, 'utf8'))
  } catch {
    return undefined
  }
  if (!jsonObject(manifest) || !jsonString(manifest.programSha256)) return undefined
  if (sha256File(cachedProgram) !== manifest.programSha256) return undefined
  const cachedSymbols = join(cachedDir, 'aot-symbols.json')
  let symbols: BunProgramSymbol[] | undefined
  if (aot) {
    if (!existsSync(cachedSymbols)) return undefined
    let parsedSymbols: unknown
    try {
      parsedSymbols = JSON.parse(readFileSync(cachedSymbols, 'utf8'))
    } catch {
      return undefined
    }
    if (
      !jsonObject(parsedSymbols) ||
      parsedSymbols.programSha256 !== manifest.programSha256
    )
      return undefined
    const validated = readProgramSymbols(parsedSymbols)
    if (needsStamperSymbols) symbols = validated
    copyFileSync(cachedSymbols, symbolReceipt, constants.COPYFILE_FICLONE)
  }
  copyFileSync(cachedProgram, program, constants.COPYFILE_FICLONE)
  for (const name of optionalAotArtifacts) {
    const cachedFile = join(cachedDir, name)
    if (existsSync(cachedFile)) {
      copyFileSync(cachedFile, join(work, name), constants.COPYFILE_FICLONE)
    }
  }
  writeFileSync(programReceipt, programKey)
  console.error(`[bun-program] host cache hit ${programKey.slice(0, 12)}`)
  return reuseBunProgram({ work, compiler, aot, symbols })
}

function finalizeCompiledBunProgram({
  work,
  compiler,
  sdk,
  aot,
  template,
  compiled,
  program,
  programReceipt,
  symbolReceipt,
  cache,
}: {
  work: string
  compiler: string
  sdk: AppleSDK
  aot: boolean
  template: string
  compiled: string
  program: string
  programReceipt: string
  symbolReceipt: string
  cache?: { key: string; shareable: boolean }
}) {
  const image = macho(compiled),
    section = compiledProgramRange(image.bytes)
  const programAddress = section.address,
    bytes = image.bytes.subarray(section.offset, section.offset + section.size)
  const programSha256 = createHash('sha256').update(bytes).digest('hex')
  let symbols: BunProgramSymbol[] | undefined
  if (aot) {
    // runner-toolchain-platform: darwin
    const names = execFileSync('xcrun', ['nm', '-n', '-m', compiled], {
      encoding: 'utf8',
      maxBuffer: 128 * 1024 * 1024,
      windowsHide: true,
    })
    symbols = Array.from(
      names.matchAll(/^([0-9a-f]+) \(__BUN\w*,__bun\w*\) non-external (.+)$/gm),
      ([, address, name]) => ({
        offset: Number.parseInt(address, 16) - programAddress,
        name,
      }),
    )
    if (
      !symbols.length ||
      symbols.some(({ offset }) => offset < 0 || offset >= bytes.length)
    )
      throw new Error('Bun compiler did not emit valid JavaScript symbols')
    if (sdk === 'macosx' || cache) {
      writeFileSync(symbolReceipt, JSON.stringify({ programSha256, entries: symbols }), {
        mode: 0o600,
      })
    }
  }
  writeFileSync(program, bytes)
  if (cache) {
    writeFileSync(programReceipt, cache.key)
    if (cache.shareable) {
      const programsRoot = join(bunProgramHostCacheRoot(), 'programs')
      publishDirectoryAtomically(programsRoot, join(programsRoot, cache.key), (stage) => {
        copyFileSync(program, join(stage, 'program'), constants.COPYFILE_FICLONE)
        if (aot && existsSync(symbolReceipt)) {
          copyFileSync(
            symbolReceipt,
            join(stage, 'aot-symbols.json'),
            constants.COPYFILE_FICLONE,
          )
        }
        for (const name of optionalAotArtifacts) {
          const sourceFile = join(work, name)
          if (existsSync(sourceFile)) {
            copyFileSync(sourceFile, join(stage, name), constants.COPYFILE_FICLONE)
          }
        }
        writeFileSync(join(stage, 'manifest.json'), JSON.stringify({ programSha256 }))
      })
    }
  }
  return {
    program,
    stamp: createBunStamper({
      work,
      compiler,
      template,
      compiled,
      aot,
      symbols: sdk === 'macosx' ? undefined : symbols,
    }),
  }
}

function beginPrepareBunProgram(options: PrepareBunProgramOptions) {
  const {
    engineObject,
    compiler,
    sdk,
    entry,
    work,
    define,
    tsconfig,
    aot,
    keepNames = false,
    workerEntries = [],
    cacheSources,
    sdkPath,
  } = options
  const compiled = join(work, 'compiled', 'PeachCoreHost')
  const { template, templateKey } = ensureBunTemplate({
    engineObject,
    sdk,
    work,
    sdkPath,
  })
  const program = join(work, 'program')
  const programReceipt = join(work, 'program.inputs')
  const symbolReceipt = join(work, 'aot-symbols.json')
  const needsStamperSymbols = aot && sdk !== 'macosx'
  const cache = computeProgramCacheKey({
    sdk,
    aot,
    keepNames,
    define,
    entry,
    workerEntries,
    tsconfig,
    cacheSources,
    compiler,
    templateKey,
  })
  if (
    cache &&
    existsSync(program) &&
    (!needsStamperSymbols || existsSync(symbolReceipt)) &&
    existsSync(programReceipt) &&
    readFileSync(programReceipt, 'utf8') === cache.key
  ) {
    const symbols = needsStamperSymbols
      ? readProgramSymbols(JSON.parse(readFileSync(symbolReceipt, 'utf8')))
      : undefined
    return {
      kind: 'hit' as const,
      result: reuseBunProgram({ work, compiler, aot, symbols }),
    }
  }
  if (cache?.shareable) {
    const restored = restoreSharedProgram({
      programKey: cache.key,
      work,
      program,
      programReceipt,
      symbolReceipt,
      aot,
      needsStamperSymbols,
      compiler,
    })
    if (restored) return { kind: 'hit' as const, result: restored }
  }
  rmSync(programReceipt, { force: true })
  rmSync(join(work, 'identity-stamp'), { force: true })
  return {
    kind: 'compile' as const,
    compile: {
      compiler: hostBunCompiler([compiler]),
      entry,
      workerEntries,
      aot,
      keepNames,
      tsconfig,
      define,
      template,
      outfile: compiled,
      work,
    },
    finalize: {
      work,
      compiler,
      sdk,
      aot,
      template,
      compiled,
      program,
      programReceipt,
      symbolReceipt,
      cache,
    },
  }
}

// the engine's stamp binds a relocatable program to the final executable's uuid.
export function prepareBunProgram(options: PrepareBunProgramOptions) {
  const prepared = beginPrepareBunProgram(options)
  if (prepared.kind === 'hit') return prepared.result
  compileBunProgram(prepared.compile)
  return finalizeCompiledBunProgram(prepared.finalize)
}

export async function prepareBunProgramAsync(options: PrepareBunProgramOptions) {
  const prepared = beginPrepareBunProgram(options)
  if (prepared.kind === 'hit') return prepared.result
  await compileBunProgramAsync(prepared.compile)
  return finalizeCompiledBunProgram(prepared.finalize)
}
