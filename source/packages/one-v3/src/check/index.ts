import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs'
import { dirname, join, relative, resolve } from 'node:path'
import { bunExecutable, bunEnvironment } from '@one/bundler/bun-process'
import { sourceLoader } from '@one/bundler/pipeline'
import {
  loadOneOptions,
  loadProjectRoutes,
  nativePublicFiles,
  nativePublicWarning,
} from '@one/bundler/project-options'
import { reactCompiler } from '@one/bundler/react-compiler'
import { writeTypedRoutes } from '@one/bundler/typed-routes'
import { platformSuffixes } from '@one/route-manifest'
import { checkStylesheet } from './css'
import {
  checkImport,
  checkJavaScript,
  includesTarget,
  platformOf,
  sourceFile,
  type ModuleInfo,
} from './javascript'
import type { Diagnostic, Fix, Report, Target } from './types'

const ignored = new Set(['node_modules', 'dist', 'build', 'out', 'coverage', 'vendor'])
const platformFiles =
  /\.(?:web|native|desktop|ios|android|macos|linux|windows)(?=\.[cm]?[jt]sx?$|$)/
type Options = {
  root: string
  target?: string
  format?: string
  types?: boolean
  fix?: boolean
  reactCompiler?: 'warn' | 'error'
}

function filesAt(root: string) {
  const files: string[] = []
  function visit(directory: string) {
    for (const entry of readdirSync(join(root, directory), { withFileTypes: true })) {
      if (entry.name.startsWith('.')) continue
      const path = directory ? directory + '/' + entry.name : entry.name
      if (
        entry.isDirectory() &&
        !ignored.has(entry.name) &&
        !['one.config.ts', 'vite.config.ts'].some((config) =>
          existsSync(join(root, path, config)),
        )
      )
        visit(path)
      if (!entry.isFile() || /\.(?:d|test|spec)\.[cm]?[jt]sx?$/.test(entry.name)) continue
      if (sourceFile.test(path) || path.endsWith('.css')) files.push(path)
    }
  }
  visit('')
  return files.sort()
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

function targetOf(target = 'all'): Target | 'all' {
  switch (target) {
    case 'all':
    case 'shared':
    case 'web':
    case 'native':
    case 'ios':
    case 'android':
    case 'macos':
    case 'linux':
    case 'windows':
      return target
    default:
      throw new Error(
        '--target must be all, shared, web, native, ios, android, macos, linux or windows',
      )
  }
}

function findModule(
  files: ReadonlyMap<string, ModuleInfo>,
  from: string,
  specifier: string,
  target: Target | 'all',
) {
  if (!specifier.startsWith('.')) return
  const path = relative('.', resolve(dirname(from), specifier))
  for (const candidate of [path, path.replace(/\.[cm]?jsx?$/, ''), join(path, 'index')]) {
    const direct = files.get(candidate)
    if (direct) return direct
    const platform =
      platformOf(from) ?? (target !== 'all' && target !== 'shared' ? target : undefined)
    for (const suffix of [
      ...(platform ? platformSuffixes(platform).map((value) => '.' + value) : []),
      '',
    ])
      for (const extension of ['.ts', '.tsx', '.mts', '.cts', '.js', '.jsx']) {
        const resolved = files.get(candidate + suffix + extension)
        if (resolved) return resolved
      }
  }
}

async function readTypeDiagnostics(root: string, target: Target | 'all') {
  const diagnostics: Diagnostic[] = []
  const app = join(root, 'tsconfig.json')
  const web = join(root, 'tsconfig.web.json')
  const configs =
    target === 'web' && existsSync(web)
      ? [web]
      : target === 'all' && existsSync(web)
        ? [app, web]
        : [app]
  const tsgo = Bun.which('tsgo', { PATH: join(root, 'node_modules/.bin') })
  const tsc = Bun.which('tsc', { PATH: join(root, 'node_modules/.bin') })
  const compiler = tsgo ?? tsc
  for (const config of configs) {
    if (!existsSync(config)) {
      diagnostics.push({
        code: 'typescript-project',
        severity: 'error',
        file: relative(root, config),
        line: 1,
        column: 1,
        message: 'TypeScript project is missing.',
        hint: 'Create a tsconfig.json extending ./.one/types/tsconfig/app.json, or use --no-types for source checks.',
      })
      continue
    }
    const command = compiler
      ? [compiler, '--noEmit', '--pretty', 'false', '-p', config]
      : [bunExecutable, 'check', '--no-script', '--no-pretty', '--all', '-p', config]
    const checker = Bun.spawn(command, {
      cwd: root,
      env: compiler ? process.env : bunEnvironment(),
      stdout: 'pipe',
      stderr: 'pipe',
    })
    const [, stdout, stderr] = await Promise.all([
      checker.exited,
      Bun.readableStreamToArrayBuffer(checker.stdout),
      Bun.readableStreamToArrayBuffer(checker.stderr),
    ])
    const { exitCode } = checker
    if (exitCode === 0) continue
    const start = diagnostics.length
    let parsedAny = false
    const outputText = (
      Buffer.from(stdout).toString() + Buffer.from(stderr).toString()
    ).trim()
    let last: Diagnostic | undefined
    for (const output of outputText.split('\n')) {
      const match = /^(?:(.+)\((\d+),(\d+)\): )?error (TS\d+): (.+)$/.exec(output)
      if (!match) {
        // indented lines elaborate the error above, such as why each overload failed
        if (last && /^\s/.test(output)) last.message += '\n' + output.trimEnd()
        else last = undefined
        continue
      }
      parsedAny = true
      last = undefined
      const [, file, line, column, code, message] = match
      const rel = file ? relative(root, resolve(root, file)) : relative(root, config)
      // skip framework/dependency source diagnostics outside the checked app root
      if (rel.startsWith('..') || rel.startsWith('node_modules/')) continue
      last = {
        code: code!,
        severity: 'error',
        file: rel,
        line: Number(line ?? '1'),
        column: Number(column ?? '1'),
        message: message!,
      }
      diagnostics.push(last)
    }
    if (diagnostics.length === start && !parsedAny)
      diagnostics.push({
        code: 'typescript',
        severity: 'error',
        file: relative(root, config),
        line: 1,
        column: 1,
        message: outputText || `Type checker exited with code ${exitCode}.`,
      })
  }
  return diagnostics
}

export type CheckResult = {
  errors: number
  fixed: number
  diagnostics: Diagnostic[]
}

async function checkSources(
  options: Omit<Options, 'format'>,
  target: Target | 'all',
  document: string | undefined,
  oneOptions: Awaited<ReturnType<typeof loadOneOptions>>,
  compilerTarget: Exclude<Target, 'shared' | 'native'> | undefined,
) {
  const { root } = options
  const diagnostics: Diagnostic[] = []
  const modules = new Map<string, ModuleInfo>()
  const reports = new Map<string, Report>()
  const compiler =
    options.reactCompiler && compilerTarget
      ? reactCompiler(
          root,
          oneOptions,
          compilerTarget,
          (path, { offset, message, hint }) => {
            reports.get(path)!(
              'react-compiler',
              offset,
              message.replace(/\s*\n\s*/g, ' '),
              hint,
              undefined,
              options.reactCompiler === 'error' ? 'error' : 'warning',
            )
          },
        ).transform
      : undefined
  let fixed = 0
  const files = filesAt(root)
  const variantStems = new Set(
    files.filter((file) => platformOf(file)).map((file) => file.replace(sourceFile, '')),
  )
  const nativeFallbacks = new Set(
    files
      .filter((file) => /\.native\.[cm]?[jt]sx?$/.test(file))
      .map((file) => file.replace(platformFiles, '').replace(sourceFile, '')),
  )
  for (const file of files) {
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
    const browserFallback =
      file === document ||
      /(?:^|\/)\+html\.[cm]?[jt]sx?$/.test(file) ||
      (!filePlatform && nativeFallbacks.has(stem))
    const platform = browserFallback
      ? 'web'
      : platformOf(file.endsWith('.css') ? file.slice(0, -4) : file)
    if (!includesTarget(target, platform)) continue
    const path = join(root, file)
    let source = readFileSync(path, 'utf8')
    const start = diagnostics.length
    let report = reportFor(file, source, diagnostics)
    if (file.endsWith('.css')) {
      if (target !== 'web' && platform !== 'web')
        checkStylesheet(source, 0, report, platform === undefined)
      continue
    }
    let module = checkJavaScript(file, source, target, report, platform)
    if (options.fix) {
      const fixes = diagnostics.slice(start).flatMap(({ fix }) => (fix ? [fix] : []))
      if (fixes.length) {
        const updated = applyFixes(source, fixes)
        if (readFileSync(path, 'utf8') !== source)
          throw new Error(`File changed while applying fixes: ${file}`)
        writeFileSync(path, updated)
        fixed += fixes.length
        diagnostics.length = start
        report = reportFor(file, updated, diagnostics)
        module = checkJavaScript(file, updated, target, report, platform)
        source = updated
      }
    }
    if (module) {
      modules.set(file, module)
      reports.set(path, report)
      if (
        compiler &&
        compilerTarget &&
        module.boundary !== 'server' &&
        compiler.filter.test(path)
      ) {
        const loader = sourceLoader(path)
        if (loader)
          await compiler.run(
            { contents: source, loader },
            path,
            {
              name: compilerTarget,
              platform: compilerTarget,
              mode: 'production',
              consumer: 'client',
            },
            'file',
          )
      }
    }
  }
  for (const [file, origin] of modules) {
    const report = reports.get(join(root, file))!
    for (const edge of origin.imports)
      checkImport(
        file,
        origin,
        edge,
        findModule(modules, file, edge.name, target),
        target,
        report,
      )
  }

  return { fixed, diagnostics }
}

export async function checkProject(
  options: Omit<Options, 'format'>,
): Promise<CheckResult> {
  const { root } = options
  const target = targetOf(options.target ?? (options.reactCompiler && 'ios'))
  const compilerTarget =
    target === 'all' || target === 'shared' || target === 'native' ? undefined : target
  if (options.reactCompiler && !compilerTarget)
    throw new Error('--react-compiler requires a concrete platform target')
  const oneOptions = await loadOneOptions(root)
  const projectRoutes = await loadProjectRoutes(root, oneOptions)
  const platform = target === 'all' || target === 'shared' ? 'web' : target
  const { manifest } = projectRoutes.scan({
    platform,
    native: platform !== 'web',
    ignored: oneOptions.router?.ignoredRouteFiles,
  })
  const document = manifest.document
    ? relative(root, resolve(projectRoutes.directory, manifest.document))
    : undefined
  const check = () => checkSources(options, target, document, oneOptions, compilerTarget)
  const declareRoutes = () =>
    writeTypedRoutes({
      root,
      projectRoutes,
      platform: target === 'all' || target === 'shared' ? undefined : platform,
      router: { ignoredRouteFiles: oneOptions.router?.ignoredRouteFiles },
      app: oneOptions.app,
    })

  let sources: Awaited<ReturnType<typeof check>>
  let types: Diagnostic[] = []
  if (options.types === false) {
    sources = await check()
  } else if (options.fix || options.reactCompiler) {
    sources = await check()
    await declareRoutes()
    types = await readTypeDiagnostics(root, target)
  } else {
    // the compiler needs the route declarations before it can overlap the source checks
    await declareRoutes()
    const [typeResult, sourceResult] = await Promise.allSettled([
      readTypeDiagnostics(root, target),
      check(),
    ])
    if (sourceResult.status === 'rejected') throw sourceResult.reason
    if (typeResult.status === 'rejected') throw typeResult.reason
    sources = sourceResult.value
    types = typeResult.value
  }
  const { fixed, diagnostics } = sources
  for (const diagnostic of types) diagnostics.push(diagnostic)
  const publicWarning =
    oneOptions.native &&
    target !== 'web' &&
    target !== 'shared' &&
    nativePublicWarning(nativePublicFiles(root, oneOptions.native.public))
  if (publicWarning)
    diagnostics.push({
      code: 'native-public-size',
      severity: 'warning',
      file: 'public',
      line: 1,
      column: 1,
      message: publicWarning,
    })
  diagnostics.sort(
    (a, b) =>
      a.file.localeCompare(b.file) ||
      a.line - b.line ||
      a.column - b.column ||
      a.code.localeCompare(b.code),
  )
  const errors = diagnostics.filter(({ severity }) => severity === 'error').length
  return { errors, fixed, diagnostics }
}

// a property or export that does not exist reads as undefined at runtime, so a
// native release build emits nothing while the type checker reports one
const MISSING_MEMBER = new Set(['TS2339', 'TS2551', 'TS2305', 'TS2724', 'TS2614'])

export async function missingMembers(
  root: string,
  target: 'ios' | 'android' | 'macos' | 'linux' | 'windows',
) {
  const oneOptions = await loadOneOptions(root)
  await writeTypedRoutes({
    root,
    projectRoutes: await loadProjectRoutes(root, oneOptions),
    platform: target,
    router: { ignoredRouteFiles: oneOptions.router?.ignoredRouteFiles },
    app: oneOptions.app,
  })
  const diagnostics = await readTypeDiagnostics(root, target)
  return diagnostics.filter(({ code }) => MISSING_MEMBER.has(code))
}

export async function runCheck(options: Options) {
  const { format = 'agent' } = options
  if (format !== 'agent' && format !== 'json')
    throw new Error('--format must be agent or json')
  const { errors, fixed, diagnostics } = await checkProject(options)
  if (format === 'json') console.log(JSON.stringify({ errors, fixed, diagnostics }))
  else {
    for (const { code, severity, file, line, column, message, hint } of diagnostics) {
      console.log(`${file}:${line}:${column} ${severity} [${code}] ${message}`)
      if (hint) console.log('  ' + hint)
    }
    console.log(
      `one check: ${errors} errors, ${diagnostics.length - errors} warnings${fixed ? ', ' + fixed + ' fixes applied' : ''}`,
    )
  }
  return errors ? 1 : 0
}
