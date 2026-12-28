import { pathToFileURL } from 'node:url'
import { frameworkFile } from '@one/bundler/framework-files'
import { matchRoute } from '@one/route-manifest/match'
import {
  discoverTests,
  formatPerformance,
  printTestResults,
  runTests,
} from '../../one-v3/src/testing/runTests'
import type { TestResult, TestSuite } from '../../one-v3/src/testing/runTests'
import type { TestTarget } from '../../one-v3/src/testing/types'
import type { WebAudit } from './testWebAudit'
import type { PageRoute } from '@one/route-manifest'

type Options = {
  root: string
  paths: string[]
  target?: string
  platform?: string
  runtime?: string
  trace?: boolean
  grep?: string
  fps?: boolean
  json?: boolean
  url?: string
  app?: string
  device?: string
  bundleId?: string
  scheme?: string
}

export async function testCommand(options: Options, releaseRoot?: URL) {
  const target = options.target ?? 'headless'
  const grep = options.grep === undefined ? undefined : new RegExp(options.grep)
  const files = discoverTests(options.root, options.paths)
  if (!files.length)
    throw new Error('No authored tests found. Add a *.one.test.ts file or pass its path.')
  const nativeOptions =
    options.app || options.device || options.bundleId || options.scheme
  if (options.trace && target !== 'headless')
    throw new Error('--trace requires the headless target')
  if (options.url && target !== 'web') throw new Error('--url requires the web target')
  if (
    options.platform !== undefined &&
    (target !== 'headless' || options.platform !== 'ios')
  )
    throw new Error('--platform ios requires the headless target')
  let suite: TestSuite
  if (target === 'headless') {
    if (options.fps) throw new Error('--fps requires a real target')
    if (nativeOptions) throw new Error('Native app options require a native test target')
    const installed =
      releaseRoot && options.runtime === undefined ? releaseRoot : undefined
    const runtime = installed
      ? await (await import('./nativeRelease')).installWebRuntime(installed, 'headless')
      : options.runtime
    if (options.platform === 'ios') {
      let entry = pathToFileURL(
        frameworkFile('packages/one-v3/src/testing/headlessIOSBuild.ts'),
      )
      if (releaseRoot) {
        const { installNativeRelease, nativeCompilerPackage, nativeToolEntry } =
          await import('./nativeRelease')
        const label = 'iOS test support'
        const packageRoot = await installNativeRelease(
          options.root,
          releaseRoot,
          [nativeCompilerPackage],
          label,
        )
        entry = pathToFileURL(nativeToolEntry(packageRoot, 'apple', label))
      }
      const {
        prepareHeadlessIOS,
      }: Pick<
        typeof import('../../one-v3/src/testing/headlessIOSBuild'),
        'prepareHeadlessIOS'
      > = await import(entry.href)
      suite = await prepareHeadlessIOS(options.root, runtime)
    } else {
      const { prepareHeadless } = await import('../../one-v3/src/testing/headlessDriver')
      suite = await prepareHeadless(options.root, runtime)
    }
  } else if (target === 'web') {
    if (nativeOptions || options.runtime)
      throw new Error('The web target builds with the installed framework')
    const { prepareWeb } = await import('./testWebDriver')
    suite = await prepareWeb(options.root, Boolean(options.fps), options.url)
  } else if (
    target === 'ios' ||
    target === 'macos' ||
    target === 'android' ||
    target === 'linux' ||
    target === 'windows'
  ) {
    if (options.runtime)
      throw new Error('Use --app <built app> or --bundle-id for a native test')
    const { prepareNative } = await import('./testNative/driver')
    suite = await prepareNative(target, options)
  } else {
    throw new Error(`Unknown test target ${target}`)
  }
  try {
    const results = await runTests(
      options.root,
      files,
      suite,
      target,
      Boolean(options.trace),
      Boolean(options.fps),
      grep,
    )
    if (grep && !results.length)
      throw new Error(`No test cases match ${grep} on the ${target} target`)
    return printTestResults(target, results, options.json) ? 0 : 1
  } finally {
    await suite.close()
  }
}

export type VerifyReport = {
  target: TestTarget
  build: { passed: boolean; error?: string }
  tests: TestResult[]
  audits: WebAudit[]
  failures: string[]
  passed: boolean
}

function auditPaths(pages: PageRoute[], routeMap: Record<string, string>) {
  const routes = pages.filter(
    (route) =>
      !route.slot && !route.intercept && route.segments.at(-1)?.kind !== 'notFound',
  )
  const staticSegments = new Set(
    routes.flatMap(({ segments }) =>
      segments.flatMap((segment) => (segment.kind === 'static' ? [segment.value] : [])),
    ),
  )
  let sample = 'sample'
  while (staticSegments.has(sample)) sample += '-sample'
  const staticSamples = new Map<PageRoute, string>()
  if (
    routes.some(
      ({ mode, segments }) =>
        mode === 'ssg' && segments.some((segment) => 'optional' in segment),
    )
  ) {
    for (const path of Object.keys(routeMap)) {
      if (path.includes('[')) continue
      const match = matchRoute(routes, path)
      if (match?.route.mode === 'ssg' && !staticSamples.has(match.route))
        staticSamples.set(match.route, path)
    }
  }
  const longestRoute = Math.max(0, ...routes.map(({ segments }) => segments.length))
  return routes.map((route) => {
    const dynamic = route.segments.some((segment) => 'optional' in segment)
    const generated = dynamic ? staticSamples.get(route) : undefined
    if (generated !== undefined) return { route, path: generated }
    const makePath = (grouped: boolean, catchAllLength: number) =>
      '/' +
      route.segments
        .flatMap((segment) => {
          switch (segment.kind) {
            case 'group':
              return grouped ? [`(${segment.value})`] : []
            case 'static':
              return [encodeURIComponent(segment.value)]
            case 'param':
              return [sample]
            case 'catchAll':
              return Array.from({ length: catchAllLength }, () => sample)
            default:
              return []
          }
        })
        .join('/')
    for (const length of [1, longestRoute + 1]) {
      for (const grouped of [false, true]) {
        const path = makePath(grouped, length)
        if (matchRoute(routes, path)?.route === route) return { route, path }
      }
    }
    return { route, path: undefined }
  })
}

export async function verifyProject(options: Options): Promise<VerifyReport> {
  if (
    (options.target && options.target !== 'web') ||
    options.url ||
    options.trace ||
    options.platform !== undefined ||
    options.runtime ||
    options.app ||
    options.device ||
    options.bundleId ||
    options.scheme
  )
    throw new Error('one verify builds and audits the web target')
  const report: VerifyReport = {
    target: 'web',
    build: { passed: false },
    tests: [],
    audits: [],
    failures: [],
    passed: false,
  }
  try {
    const { buildTestWeb, serveTestWeb } = await import('./testWebDriver')
    const { auditWeb } = await import('./testWebAudit')
    const build = await buildTestWeb(options.root, true)
    report.build.passed = true
    const suite = await serveTestWeb(build, true)
    try {
      try {
        const files = discoverTests(options.root, options.paths)
        report.tests = await runTests(
          options.root,
          files,
          suite,
          'web',
          false,
          Boolean(options.fps),
        )
      } catch (error) {
        report.failures.push(String(error))
      }
      for (const { route, path } of auditPaths(build.manifest.pages, build.routeMap)) {
        if (path === undefined) {
          report.failures.push(`No reachable audit path for ${route.file}`)
          continue
        }
        for (const appearance of ['light', 'dark'] as const) {
          for (const width of [390, 1024]) {
            try {
              const app = await suite.open({ path, appearance, width })
              try {
                report.audits.push(await auditWeb(app, path, width, appearance))
              } finally {
                await app.close()
              }
            } catch (error) {
              report.failures.push(`${path} ${appearance} ${width}px: ${String(error)}`)
            }
          }
        }
      }
    } finally {
      await suite.close()
    }
    report.passed =
      !report.failures.length &&
      report.tests.every((test) => !test.error) &&
      report.audits.every((audit) => audit.passed)
  } catch (error) {
    const message = error instanceof Error ? error.message : String(error)
    if (report.build.passed) report.failures.push(message)
    else report.build.error = message
  }
  return report
}

export async function verifyCommand(options: Options) {
  const report = await verifyProject(options)
  if (options.json) console.log(JSON.stringify(report, null, 2))
  else {
    console.log(report.build.passed ? 'PASS build' : `FAIL build · ${report.build.error}`)
    printTestResults('web', report.tests)
    for (const audit of report.audits) {
      console.log(
        `${audit.passed ? 'PASS' : 'FAIL'} ${audit.path} ${audit.appearance} ${audit.width}px · ${audit.accessibility.length} accessible nodes · ${audit.unnamedControls.length} unnamed controls · ${audit.overflow.length} layout overflows · ${audit.dynamicTypeOverflow.length} large-text overflows · scroll ${audit.scroll.status}`,
      )
      if (audit.scroll.performance)
        console.log(`  ${formatPerformance(audit.scroll.performance)}`)
      for (const issue of [...audit.unnamedControls, ...audit.pageErrors])
        console.log(`  ${issue}`)
      for (const issue of [...audit.overflow, ...audit.dynamicTypeOverflow])
        console.log(
          `  ${issue.kind} · ${issue.selector} (${issue.component}) · width +${issue.widthDelta}px · height +${issue.heightDelta}px`,
        )
    }
    for (const error of report.failures) console.error(error)
  }
  return report.passed ? 0 : 1
}
