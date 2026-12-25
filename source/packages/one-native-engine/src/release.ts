import { execFile } from 'node:child_process'
import { createHash, randomUUID } from 'node:crypto'
import { cp, mkdir, readFile, stat, writeFile } from 'node:fs/promises'
import { promisify } from 'node:util'
import { frameworkFile } from '@one/bundler/framework-files'
import { join, resolve } from '@one/bundler/host-paths'
import { writeNativeAotGraph } from './aot'
import { formatAotCoverage, readAotCoverage } from './aotCoverage'
import { extractCompiledProgram, nativeRuntimeTemplate } from './machO'
import type { NativeReleaseBundle } from './types'

const execute = promisify(execFile)

export interface NativeReleaseOptions {
  bundle: NativeReleaseBundle
  engineDir: string
  platform: 'iphoneos' | 'iphonesimulator'
  outDir: string
  deploymentTarget: string
  signingIdentity?: string
}

export async function compileNativeRelease(options: NativeReleaseOptions) {
  if (!/^\d+\.\d+(?:\.\d+)?$/.test(options.deploymentTarget)) {
    throw new Error('iOS deployment target must be a numeric version')
  }
  const output = resolve(options.outDir, randomUUID())
  const frameworksDir = join(output, 'Frameworks')
  const template = resolve(options.engineDir, 'ios', options.platform)
  const runtimeFile = join(template, 'Bun.framework/Bun')
  const compiler = resolve(options.engineDir, 'bun')
  const runtime = await readFile(runtimeFile)
  const compilerBytes = await readFile(compiler)
  await mkdir(frameworksDir, { recursive: true })
  await Promise.all(
    ['Bun', 'BunCompat'].map((name) =>
      cp(join(template, `${name}.framework`), join(frameworksDir, `${name}.framework`), {
        recursive: true,
      }),
    ),
  )
  const entry = await writeNativeAotGraph(options.bundle.aot, output)
  const runtimeTemplate = join(output, 'runtime-template')
  const compiled = join(output, 'compiled')
  const program = join(output, 'program')
  await writeFile(runtimeTemplate, nativeRuntimeTemplate(runtime), { mode: 0o755 })
  const compilation = await execute(
    compiler,
    [
      'compile',
      '--no-script',
      entry,
      '--production',
      '--explain=json',
      `--tsconfig-override=${join(output, 'tsconfig.json')}`,
      ...Object.entries(options.bundle.aot.define).map(
        ([key, value]) => `--define=${key}=${value}`,
      ),
      ...(options.platform === 'iphoneos' ? ['--aot-huge-heap'] : []),
      `--compile-executable-path=${runtimeTemplate}`,
      `--outfile=${compiled}`,
    ],
    {
      env: { ...process.env, NODE_ENV: 'production', BUN_AOT_REPLACE_WRITTEN: '1' },
      maxBuffer: 16 * 1024 * 1024,
    },
  )
  const compilerReport = join(output, 'aot-report.log')
  const report = compilation.stdout + compilation.stderr
  await writeFile(compilerReport, report)
  const aotCoverage = readAotCoverage(report)
  await writeFile(join(output, 'aot-coverage.json'), JSON.stringify(aotCoverage))
  console.log(formatAotCoverage(aotCoverage))
  const programBytes = extractCompiledProgram(await readFile(compiled))
  await writeFile(program, programBytes)
  const compat = join(frameworksDir, 'BunCompat.framework/BunCompat')
  const target = `arm64-apple-ios${options.deploymentTarget}${options.platform === 'iphonesimulator' ? '-simulator' : ''}`
  await execute('xcrun', [
    '--sdk',
    options.platform,
    'clang',
    '-target',
    target,
    '-dynamiclib',
    frameworkFile('packages/one-native-engine/native/bun-compat.c'),
    '-install_name',
    '@rpath/BunCompat.framework/BunCompat',
    `-Wl,-sectcreate,__TEXT,__bun,${program}`,
    '-Wl,-sectalign,__TEXT,__bun,0x4000',
    '-o',
    compat,
  ])
  for (const name of ['BunCompat', 'Bun']) {
    await execute('codesign', [
      '--force',
      '--sign',
      options.signingIdentity ?? '-',
      '--timestamp=none',
      join(frameworksDir, `${name}.framework`),
    ])
  }
  const marker = join(output, 'main.jsbundle')
  await writeFile(marker, '/*bun-compiled-entry*/')
  return {
    frameworksDir,
    marker,
    programBytes: programBytes.length,
    runtimeBytes: runtime.length,
    compatBytes: (await stat(compat)).size,
    compilerSha256: createHash('sha256').update(compilerBytes).digest('hex'),
    runtimeSha256: createHash('sha256').update(runtime).digest('hex'),
    compilerReport,
    aotCoverage,
  }
}
