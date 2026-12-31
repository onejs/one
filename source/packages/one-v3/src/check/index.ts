import {
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  unlinkSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { bunExecutable, bunEnvironment } from '@one/bundler/bun-process'
import { scanStylesheet } from '@one/bundler/css-syntax'
import { join, relative, resolve } from '@one/bundler/host-paths'
import { parseSync, visitorKeys } from '@one/bundler/oxc'
import { sourceLoader } from '@one/bundler/pipeline'
import {
  loadOneOptions,
  loadProjectRoutes,
  nativePublicFiles,
  nativePublicWarning,
} from '@one/bundler/project-options'
import { reactCompiler } from '@one/bundler/react-compiler'
import { createPathsMatcher, getTsconfig } from '@one/bundler/tsconfig-paths'
import { writeTypedRoutes } from '@one/bundler/typed-routes'
import {
  checkSources,
  ignored,
  insideNestedProject,
  isCheckFile,
  nestedProjectFiles,
} from './sources'
import type { Diagnostic, Report, Target } from './types'

type Options = {
  root: string
  target?: string
  format?: string
  types?: boolean
  fix?: boolean
  reactCompiler?: 'warn' | 'error'
}

const nameAt = (root: string, path: string) => relative(root, resolve(root, path))

function canResolvePackage(root: string, specifier: string) {
  try {
    createRequire(resolve(root, 'package.json')).resolve(specifier)
    return true
  } catch {
    return false
  }
}

function filesAt(root: string, declarations: string[]) {
  const files: string[] = []
  function visit(directory: string) {
    for (const entry of readdirSync(join(root, directory), { withFileTypes: true })) {
      if (entry.name.startsWith('.')) continue
      const path = directory ? directory + '/' + entry.name : entry.name
      if (
        entry.isDirectory() &&
        !ignored.has(entry.name) &&
        !nestedProjectFiles.some((config) => existsSync(join(root, path, config)))
      )
        visit(path)
      if (!entry.isFile()) continue
      if (/\.d\.[cm]?ts$/.test(path)) declarations.push(join(root, path))
      else if (isCheckFile(path)) files.push(path)
    }
  }
  visit('')
  return files.sort()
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

type Sources = Awaited<ReturnType<typeof checkProjectSources>>

async function readTypeDiagnostics(
  root: string,
  target: Target | 'all',
  sources: (errors: Diagnostic[]) => Promise<Sources | undefined>,
) {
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
  const read = async (config: string) => {
    const diagnostics: Diagnostic[] = []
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
      return diagnostics
    }
    const command = compiler
      ? [compiler, '--noEmit', '--pretty', 'false', '-p', config]
      : [bunExecutable, 'check', '--no-script', '--no-pretty', '--all', '-p', config]
    const checker = Bun.spawn(command, {
      cwd: root,
      env: compiler ? process.env : bunEnvironment(),
      stdout: 'pipe',
      stderr: 'pipe',
      windowsHide: true,
    })
    const [, stdout, stderr] = await Promise.all([
      checker.exited,
      Bun.readableStreamToArrayBuffer(checker.stdout),
      Bun.readableStreamToArrayBuffer(checker.stderr),
    ])
    const { exitCode } = checker
    if (exitCode === 0) return diagnostics
    let parsedAny = false
    const outputText = (
      Buffer.from(stdout).toString() + Buffer.from(stderr).toString()
    ).trim()
    let last: Diagnostic | undefined
    for (const output of outputText.split(/\r?\n/)) {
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
      const rel = nameAt(root, file ?? config)
      // skip dependency source and nested projects; dependency declarations only
      // report with skipLibCheck off, so they show
      if (
        rel.startsWith('..') || rel.startsWith('node_modules/')
          ? !rel.endsWith('.d.ts')
          : insideNestedProject(rel, (path) => existsSync(join(root, path)))
      )
        continue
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
    if (!parsedAny)
      diagnostics.push({
        code: 'typescript',
        severity: 'error',
        file: relative(root, config),
        line: 1,
        column: 1,
        message: outputText || `Type checker exited with code ${exitCode}.`,
      })
    return diagnostics
  }
  const diagnostics: Diagnostic[] = []
  for (const config of configs) {
    const errors = await read(config)
    const checked = config === app ? await sources(errors) : undefined
    for (const error of errors)
      if (!checked?.domOnly.has(error.file)) diagnostics.push(error)
    // typescript applies the same globals to a whole program.
    if (!checked?.domFiles.size || configs.includes(web)) continue
    const project = checked.tsconfig?.config
    const files = (project?.files ?? [])
      .filter((file) => /\.d\.[cm]?ts$/.test(file))
      .map((file) => file.replace(/\/env\/(?:native|universal)\.d\.ts$/, '/env/web.d.ts'))
    files.push(...checked.declarations)
    const types = project?.compilerOptions?.types?.map((type) =>
      type === 'one/env/universal' || type === 'one/env/native' ? 'one/env/web' : type,
    )
    for (const file of checked.domFiles)
      if (/\.[cm]?tsx?$/.test(file)) files.push(join(root, file))
    if (!files.length) continue
    const directory = join(root, '.one')
    // the browser config lives below the app, so keep paths relative to the
    // original project even when its aliases use typescript's configDir.
    const paths = project?.compilerOptions?.paths
    const base = checked.tsconfig?.pathsBaseUrl ?? root
    mkdirSync(directory, { recursive: true })
    const browser = join(directory, 'dom-' + crypto.randomUUID() + '.json')
    writeFileSync(
      browser,
      JSON.stringify({
        extends: '../tsconfig.json',
        compilerOptions: {
          lib: ['ESNext', 'DOM', 'DOM.Iterable'],
          jsxImportSource: 'react',
          moduleSuffixes: ['.web', ''],
          incremental: false,
          composite: false,
          paths:
            paths &&
            Object.fromEntries(
              Object.entries(paths).map(([name, targets]) => [
                name,
                targets.map((path) => resolve(base, path)),
              ]),
            ),
          types,
        },
        files: [...new Set(files)],
        include: [],
      }),
    )
    try {
      const shared = new Set(
        diagnostics
          .filter((d) => checked.domFiles.has(d.file))
          .map((d) => JSON.stringify(d)),
      )
      for (const error of await read(browser)) {
        if (error.file === relative(root, browser)) error.file = 'tsconfig.json'
        if (
          (checked.domFiles.has(error.file) || error.file === 'tsconfig.json') &&
          !shared.has(JSON.stringify(error))
        )
          diagnostics.push(error)
      }
    } finally {
      unlinkSync(browser)
    }
  }
  return diagnostics
}

export type CheckResult = {
  errors: number
  fixed: number
  diagnostics: Diagnostic[]
}

async function checkProjectSources(
  options: Omit<Options, 'format'>,
  target: Target | 'all',
  routes: string,
  document: string | undefined,
  oneOptions: Awaited<ReturnType<typeof loadOneOptions>>,
  compilerTarget: Exclude<Target, 'shared' | 'native'> | undefined,
) {
  const { root } = options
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
  const tsconfig = getTsconfig(root)
  const match = tsconfig && createPathsMatcher(tsconfig)
  const declarations: string[] = []
  const result = await checkSources({
    files: filesAt(root, declarations),
    matchPaths: match
      ? (name) => match(name).map((path) => nameAt(root, path))
      : undefined,
    routes,
    target: target === 'all' && oneOptions.native === false ? 'web' : target,
    document,
    hasTypegpu: canResolvePackage(root, 'typegpu'),
    media: oneOptions.style?.media ?? {},
    parsers: { parseSync, visitorKeys, scanStylesheet },
    read: (file) => readFileSync(join(root, file), 'utf8'),
    write: options.fix
      ? (file, source) => writeFileSync(join(root, file), source)
      : undefined,
    compile:
      compiler && compilerTarget
        ? async (file, source, report) => {
            const path = join(root, file)
            if (!compiler.filter.test(path)) return
            reports.set(path, report)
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
        : undefined,
  })
  return { ...result, tsconfig, declarations }
}

export async function checkProject(
  options: Omit<Options, 'format'>,
): Promise<CheckResult> {
  const { root } = options
  const oneOptions = await loadOneOptions(root)
  const target = targetOf(
    options.target ??
      (options.reactCompiler && (oneOptions.native === false ? 'web' : 'ios')),
  )
  const compilerTarget =
    target === 'all' || target === 'shared' || target === 'native' ? undefined : target
  if (options.reactCompiler && !compilerTarget)
    throw new Error('--react-compiler requires a concrete platform target')
  const projectRoutes = await loadProjectRoutes(root, oneOptions)
  const platform = target === 'all' || target === 'shared' ? 'web' : target
  const { manifest } = projectRoutes.scan({
    platform,
    native: platform !== 'web',
    ignored: oneOptions.router?.ignoredRouteFiles,
  })
  const document = manifest.document
    ? nameAt(root, resolve(projectRoutes.directory, manifest.document))
    : undefined
  const check = () =>
    checkProjectSources(
      options,
      target,
      nameAt(root, projectRoutes.directory),
      document,
      oneOptions,
      compilerTarget,
    )
  const declareRoutes = () =>
    writeTypedRoutes({
      root,
      projectRoutes,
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
    types = await readTypeDiagnostics(root, target, async () => sources)
  } else {
    // the compiler needs the route declarations before it can overlap the source checks
    await declareRoutes()
    const pending = Promise.resolve().then(check)
    ;[types, sources] = await Promise.all([
      readTypeDiagnostics(root, target, () => pending),
      pending,
    ])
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
const missingMember = ({ code, file }: Diagnostic) =>
  MISSING_MEMBER.has(code) && isCheckFile(file)

export async function missingMembers(
  root: string,
  target: 'ios' | 'android' | 'macos' | 'linux' | 'windows',
) {
  const oneOptions = await loadOneOptions(root)
  const projectRoutes = await loadProjectRoutes(root, oneOptions)
  await writeTypedRoutes({
    root,
    projectRoutes,
    router: { ignoredRouteFiles: oneOptions.router?.ignoredRouteFiles },
    app: oneOptions.app,
  })
  const diagnostics = await readTypeDiagnostics(root, target, async (errors) => {
    if (errors.some(missingMember))
      return checkProjectSources(
        { root },
        target,
        nameAt(root, projectRoutes.directory),
        undefined,
        oneOptions,
        undefined,
      )
  })
  return diagnostics.filter(missingMember)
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
