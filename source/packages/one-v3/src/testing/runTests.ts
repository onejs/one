import { mkdir, mkdtemp, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { pathToFileURL } from 'node:url'
import { createBunPlugin } from '@one/bundler/bun'
import { frameworkModule } from '@one/bundler/framework-files'
import { join, modulePath, resolve } from '@one/bundler/host-paths'
import { createUrlResource } from '@one/bundler/url-resource'
import { webAliases } from '@one/bundler/web-aliases'
import { oneErrorMessage } from '../cli/cliArguments'
import { testSession } from './sdk'
import type {
  Driver,
  OpenOptions,
  PerformanceResult,
  TestTarget,
  TraceCommit,
} from './types'

export type TestResult = {
  file: string
  name: string
  ms: number
  error?: string
  trace?: TraceCommit[]
  performance?: PerformanceResult[]
  captures?: string[]
}

export type TestSuite = {
  open(options: OpenOptions, trace?: (entry: TraceCommit) => void): Promise<Driver>
  close(): Promise<void>
}

function validate(options: OpenOptions) {
  const path = options.path ?? '/'
  if (!path.startsWith('/') || path.startsWith('//') || path.includes('\\'))
    throw new Error('open requires an app-relative path beginning with /')
  for (const size of [options.width, options.height])
    if (size !== undefined && (!Number.isSafeInteger(size) || size <= 0))
      throw new RangeError('Viewport dimensions must be positive integers')
}

export function discoverTests(root: string, paths: string[]) {
  if (paths.length) return [...new Set(paths)]
  return [
    ...new Bun.Glob('*.one.test.{ts,tsx,js,mjs}').scanSync(root),
    ...new Bun.Glob('tests/**/*.one.test.{ts,tsx,js,mjs}').scanSync(root),
  ]
    .map(modulePath)
    .sort()
}

export async function runTests(
  root: string,
  files: string[],
  suite: TestSuite,
  target: TestTarget,
  trace: boolean,
  fps = false,
  grep?: RegExp,
): Promise<TestResult[]> {
  const sdk = frameworkModule('packages/one-v3/src/testing/sdk')
  const resources = createUrlResource(root)
  const wallNow = performance.now.bind(performance)
  const results: TestResult[] = []
  const captured = new Set<string>()
  const outdir = await mkdtemp(join(tmpdir(), 'one-authored-tests-'))
  try {
    for (const [index, file] of files.entries()) {
      const registration = testSession({ tests: [] })
      const loadStart = wallNow()
      try {
        const built = await Bun.build({
          entrypoints: [resolve(root, file)],
          outdir,
          // css the test reaches is emitted beside the entry, so each output takes its own extension
          naming: { entry: `${index}.[ext]` },
          target: 'bun',
          sourcemap: 'inline',
          plugins: [
            createBunPlugin([resources.plugin, webAliases()], {
              name: 'client',
              consumer: 'client',
              mode: 'production',
              platform: 'web',
            }).plugin,
            {
              name: 'one:test-sdk',
              setup(builder) {
                builder.onResolve({ filter: /^one\/test$/ }, () => ({
                  path: sdk,
                  external: true,
                }))
              },
            },
          ],
        })
        const entry = built.outputs.find(
          (output) => output.kind === 'entry-point' && output.path.endsWith('.js'),
        )
        if (!entry) throw new Error(`Unable to load ${file}: the build emitted no script`)
        await import(pathToFileURL(entry.path).href)
        if (!registration.tests.length) throw new Error(`No tests declared in ${file}`)
      } catch (cause) {
        results.push({
          file,
          name: file,
          ms: wallNow() - loadStart,
          error: oneErrorMessage(cause),
        })
        continue
      }
      for (const { name, run, targets } of registration.tests) {
        if (targets && !targets.includes(target)) continue
        if (grep && !grep.test(name)) continue
        const start = wallNow()
        const events: TraceCommit[] = []
        const samples: PerformanceResult[] = []
        const drivers: Driver[] = []
        const captures: string[] = []
        testSession({
          tests: registration.tests,
          target,
          async open(options) {
            validate(options)
            const driver = await suite.open(
              options,
              trace ? (event) => events.push(event) : undefined,
            )
            drivers.push(driver)
            return driver
          },
          async capture(file) {
            if (!/^[\w-][\w.-]*$/.test(file))
              throw new Error(
                'Name a capture with letters, digits, dots, dashes and underscores',
              )
            if (captured.has(file)) throw new Error(`This run already captured ${file}`)
            captured.add(file)
            const path = resolve(root, '.one/captures', target, file)
            await mkdir(join(path, '..'), { recursive: true })
            await rm(path, { force: true })
            captures.push(path)
            return path
          },
        })
        let error: string | undefined
        try {
          await run()
        } catch (cause) {
          error = cause instanceof Error ? (cause.stack ?? cause.message) : String(cause)
        }
        for (const driver of drivers.reverse()) {
          try {
            try {
              if (fps) {
                if (!driver.performance)
                  throw new Error('The target has no frame sampler')
                samples.push(await driver.performance())
              }
            } finally {
              await driver.close()
            }
          } catch (cause) {
            error = [error, String(cause)].filter(Boolean).join('\n')
          }
        }
        testSession({ tests: [] })
        results.push({
          file,
          name,
          ms: wallNow() - start,
          error,
          trace: trace ? events : undefined,
          performance: fps ? samples : undefined,
          captures: captures.length ? captures : undefined,
        })
      }
    }
    return results
  } finally {
    await rm(outdir, { recursive: true, force: true })
  }
}

export function printTestResults(
  target: TestTarget,
  results: TestResult[],
  json = false,
) {
  const passed = results.every((test) => !test.error)
  if (json) console.log(JSON.stringify({ target, passed, tests: results }, null, 2))
  else {
    for (const test of results) {
      console.log(
        `${test.error ? 'FAIL' : 'PASS'} ${test.name} (${test.ms.toFixed(1)} ms)`,
      )
      if (test.error) console.error(test.error)
      for (const entry of test.trace ?? [])
        console.log(
          `  ${entry.atMs.toFixed(2)} virtual ms · ${entry.commitMs.toFixed(2)} ms commit · ${entry.operations.join(', ')}`,
        )
      for (const file of test.captures ?? []) console.log(`  ${file}`)
      for (const sample of test.performance ?? [])
        console.log(`  ${formatPerformance(sample)}`)
    }
  }
  return passed
}

export function formatPerformance(sample: PerformanceResult) {
  return `${sample.fps.toFixed(1)} fps · p95 ${sample.p95FrameMs.toFixed(1)} ms · ${sample.overRefreshPct.toFixed(1)}% over refresh · ${sample.cpuPct.toFixed(1)}% CPU`
}
