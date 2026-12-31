// every file here is named from the project's root with /, on windows too
import { posix } from 'node:path'
import { platformSuffixes } from '@one/route-manifest'
import { createAtomicStyles } from '../style/atomic'
import { checkStylesheet } from './css'
import {
  checkImport,
  checkJavaScript,
  includesTarget,
  platformOf,
  sourceFile,
  type ModuleInfo,
} from './javascript'
import type { Diagnostic, Fix, Report, Target, SourceParsers } from './types'

const { dirname, join } = posix

export const ignored = new Set([
  'node_modules',
  'dist',
  'build',
  'out',
  'coverage',
  'vendor',
])
const platformFiles =
  /\.(?:web|native|desktop|ios|android|macos|linux|windows)(?=\.[cm]?[jt]sx?$|$)/
// a nested app or package (such as a vendored file: dependency) and a build's output, native
// and web, are not this app's source
export const nestedProjectFiles = [
  'one.config.ts',
  'vite.config.ts',
  'package.json',
  'one-entry.tsx',
  '.one-build',
]

// `file` is `/`-separated, relative to the app root
export function insideNestedProject(file: string, exists: (path: string) => boolean) {
  for (
    let directory = posix.dirname(file);
    directory !== posix.dirname(directory);
    directory = posix.dirname(directory)
  )
    if (nestedProjectFiles.some((config) => exists(posix.join(directory, config))))
      return true
  return false
}

function reportFor(file: string, source: string, diagnostics: Diagnostic[]): Report {
  const lineStarts = [0]
  for (
    let length = source.indexOf('\n');
    length !== -1;
    length = source.indexOf('\n', length + 1)
  )
    lineStarts.push(length + 1)
  return (
    code,
    offset,
    message,
    hint,
    fix,
    severity = code.startsWith('perf-') ? 'warning' : 'error',
  ) => {
    let low = 0
    let high = lineStarts.length
    while (low + 1 < high) {
      const mid = (low + high) >>> 1
      if (lineStarts[mid]! > offset) high = mid
      else low = mid
    }
    diagnostics.push({
      code,
      severity,
      file,
      line: low + 1,
      column: offset - lineStarts[low]! + 1,
      message,
      hint,
      fix,
    })
  }
}

function applyFixes(source: string, fixes: Fix[]) {
  let end = source.length
  for (const fix of fixes.sort((a, b) => b.start - a.start)) {
    if (fix.end > end) continue
    source = source.slice(0, fix.start) + fix.text + source.slice(fix.end)
    end = fix.start
  }
  return source
}

// the checked module an import names, from files keyed `/`-separated
export function findModule<T>(
  lookup: (path: string) => T | undefined,
  from: string,
  specifier: string,
  target: Target | 'all',
  matchPaths?: (name: string) => string[],
) {
  const paths = specifier.startsWith('.')
    ? [join(dirname(from), specifier)]
    : (matchPaths?.(specifier) ?? [])
  for (const path of paths)
    for (const candidate of [
      path,
      path.replace(/\.[cm]?jsx?$/, ''),
      join(path, 'index'),
    ]) {
      const direct = lookup(candidate)
      if (direct) return direct
      const platform =
        target === 'web'
          ? 'web'
          : (platformOf(from) ??
            (target !== 'all' && target !== 'shared' ? target : undefined))
      for (const suffix of [
        ...(platform ? platformSuffixes(platform).map((value) => '.' + value) : []),
        '',
      ])
        for (const extension of ['.ts', '.tsx', '.mts', '.cts', '.js', '.jsx']) {
          const resolved = lookup(candidate + suffix + extension)
          if (resolved) return resolved
        }
    }
}

export function isCheckFile(file: string) {
  return (
    (sourceFile.test(file) || file.endsWith('.css')) &&
    !/\.(?:d|test|spec)\.[cm]?[jt]sx?$/.test(file) &&
    // test code: __tests__ anywhere, and the project's own test or tests folder (a
    // nested one can be a route)
    !/(?:^|\/)__tests__\/|^tests?\//.test(file)
  )
}

export function checkSourceDiff(
  files: Record<string, string>,
  changed: readonly string[],
  parsers: SourceParsers,
) {
  const exists = (path: string) => Object.hasOwn(files, path)
  const paths = changed.filter(
    (path) =>
      exists(path) &&
      isCheckFile(path) &&
      !path
        .split('/')
        .some((part) => !part || part.startsWith('.') || ignored.has(part)) &&
      !insideNestedProject(path, exists),
  )
  return checkSources({
    files: Object.keys(files),
    paths,
    read: (path) => files[path]!,
    parsers,
  })
}

export async function checkSources(options: {
  files: string[]
  routes?: string
  matchPaths?: (name: string) => string[]
  paths?: readonly string[]
  read: (file: string) => string
  parsers: SourceParsers
  target?: Target | 'all'
  document?: string
  hasTypegpu?: boolean
  // the config's media queries, where the config is known
  media?: Record<string, string>
  write?: (file: string, source: string) => void
  compile?: (file: string, source: string, report: Report) => Promise<void>
}) {
  const { files, read, parsers, target = 'all', document } = options
  const diagnostics: Diagnostic[] = []
  const modules = new Map<string, ModuleInfo>()
  const domFiles = new Set<string>()
  const reports = new Map<string, Report>()
  const condition =
    options.media && createAtomicStyles(undefined, options.media).condition
  let fixed = 0
  const variantStems = new Set(
    files.filter((file) => platformOf(file)).map((file) => file.replace(sourceFile, '')),
  )
  const nativeFallbacks = new Set(
    files
      .filter((file) => /\.native\.[cm]?[jt]sx?$/.test(file))
      .map((file) => file.replace(platformFiles, '').replace(sourceFile, '')),
  )
  function fileTarget(file: string) {
    const stem = file.replace(sourceFile, '')
    return file === document ||
      /(?:^|\/)\+html\.[cm]?[jt]sx?$/.test(file) ||
      (!platformOf(file) && nativeFallbacks.has(stem))
      ? 'web'
      : platformOf(file.endsWith('.css') ? file.slice(0, -4) : file)
  }
  for (const file of options.paths ?? files) {
    const stem = file.replace(sourceFile, '')
    const filePlatform = platformOf(file)
    if (target !== 'all' && target !== 'shared') {
      const suffixes = platformSuffixes(target)
      const rank = filePlatform ? suffixes.indexOf(filePlatform) : suffixes.length
      if (
        rank >= 0 &&
        suffixes
          .slice(0, rank)
          .some((suffix) =>
            variantStems.has(stem.replace(platformFiles, '') + '.' + suffix),
          )
      )
        continue
    }
    const platform = fileTarget(file)
    if (!includesTarget(target, platform)) continue
    let source = read(file)
    const start = diagnostics.length
    let report = reportFor(file, source, diagnostics)
    if (file.endsWith('.css')) {
      if (target !== 'web' && platform !== 'web')
        checkStylesheet(source, 0, report, platform === undefined, parsers.scanStylesheet)
      continue
    }
    let module = checkJavaScript(
      file,
      source,
      target,
      report,
      platform,
      parsers,
      condition,
    )
    if (options.write) {
      const fixes = diagnostics.slice(start).flatMap(({ fix }) => (fix ? [fix] : []))
      if (fixes.length) {
        const updated = applyFixes(source, fixes)
        if (read(file) !== source)
          throw new Error(`File changed while applying fixes: ${file}`)
        options.write(file, updated)
        fixed += fixes.length
        diagnostics.length = start
        report = reportFor(file, updated, diagnostics)
        module = checkJavaScript(
          file,
          updated,
          target,
          report,
          platform,
          parsers,
          condition,
        )
        source = updated
      }
    }
    if (module) {
      modules.set(file, module)
      if (module.dom) domFiles.add(file)
      reports.set(file, report)
      if (options.compile && module.boundary !== 'server')
        await options.compile(file, source, report)
    }
  }
  // a changed importer can cross an unchanged module's client/server boundary
  const available = options.paths && new Set(files)
  function lookup(path: string) {
    if (!modules.has(path) && available?.delete(path) && sourceFile.test(path)) {
      const info = checkJavaScript(
        path,
        read(path),
        target,
        undefined,
        fileTarget(path),
        parsers,
      )
      if (info) modules.set(path, info)
    }
    return modules.get(path)
  }
  const domOnly = new Set<string>()
  if (domFiles.size && !options.paths) {
    // an app import of a dom entry gets the native proxy. helpers imported
    // independently by both the app and the page must pass both checks.
    const available = new Set(files)
    function follow(queue: Set<string>, platform: Target | 'all') {
      const pathOf = (path: string) =>
        modules.has(path) ||
        (platform === 'web' && available.has(path) && sourceFile.test(path))
          ? path
          : undefined
      for (const file of queue) {
        if (!modules.has(file)) {
          const source = read(file)
          const report = reportFor(file, source, diagnostics)
          const info = checkJavaScript(
            file,
            source,
            'web',
            report,
            fileTarget(file),
            parsers,
            condition,
          )
          if (!info) continue
          modules.set(file, info)
          reports.set(file, report)
        }
        for (const { name } of modules.get(file)!.imports) {
          const next = findModule(pathOf, file, name, platform, options.matchPaths)
          if (next && !modules.get(next)?.dom) queue.add(next)
        }
      }
    }
    follow(domFiles, 'web')
    const app = new Set<string>()
    for (const file of modules.keys())
      if (!domFiles.has(file) || file.startsWith((options.routes ?? 'routes') + '/'))
        app.add(file)
    follow(app, target)
    const helpers = new Set<string>()
    for (const file of domFiles) {
      if (app.has(file)) continue
      domOnly.add(file)
      if (modules.get(file)?.browser === false) helpers.add(file)
    }
    if (helpers.size) {
      for (let i = diagnostics.length - 1; i >= 0; i--) {
        const { file, code } = diagnostics[i]!
        if (helpers.has(file) && code !== 'react-compiler') diagnostics.splice(i, 1)
      }
      for (const file of helpers) {
        const info = checkJavaScript(
          file,
          read(file),
          'web',
          reports.get(file),
          fileTarget(file),
          parsers,
          condition,
        )
        if (info) modules.set(file, info)
      }
    }
  }
  for (const [file, report] of reports) {
    const origin = modules.get(file)!
    for (const edge of origin.imports) {
      if (
        options.hasTypegpu === false &&
        (edge.name === 'one/game' || edge.name.startsWith('one/game/'))
      ) {
        report(
          'missing-peer',
          edge.start,
          'one/game requires the optional peer dependency "typegpu".',
          'Install it with: bun add typegpu',
        )
      }
      checkImport(
        file,
        origin,
        edge,
        findModule(
          lookup,
          file,
          edge.name,
          origin.browser ? 'web' : target,
          options.matchPaths,
        ),
        target,
        report,
      )
    }
  }

  return { fixed, diagnostics, domFiles, domOnly }
}
