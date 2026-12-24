import { randomUUID } from 'node:crypto'
import {
  mkdirSync,
  readFileSync,
  readdirSync,
  realpathSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { dirname, join, relative, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { parseSync, Visitor } from 'oxc-parser'
import { formatDiagnostics, type CompilerOptions, type Snapshot } from 'typescript/async'
import { serverFS } from 'typescript/fs'
import { createCompilerAPI } from './native-typescript'

export function writeDeclarations(output: string, declarations: Map<string, string>) {
  mkdirSync(output, { recursive: true })
  const existing = new Set<string>()
  for (const entry of readdirSync(output, { recursive: true, withFileTypes: true })) {
    if (entry.isFile()) existing.add(join(entry.parentPath, entry.name))
  }
  for (const [file, text] of declarations) {
    const bytes = Buffer.from(text)
    if (existing.delete(file) && readFileSync(file).equals(bytes)) continue
    mkdirSync(dirname(file), { recursive: true })
    const staged = `${file}.${process.pid}.${randomUUID()}.tmp`
    writeFileSync(staged, bytes)
    renameSync(staged, file)
  }
  for (const file of existing) if (!file.endsWith('.tmp')) rmSync(file, { force: true })
  return [...declarations.keys()]
}

function parseDeclaration(source: string, file: string) {
  const parsed = parseSync(file, source, {
    lang: 'dts',
    sourceType: 'module',
    showSemanticErrors: true,
  })
  if (parsed.errors.length)
    throw new Error(
      `cannot parse declaration ${file}:\n${parsed.errors.map((error) => error.message).join('\n')}`,
    )
  return parsed.program
}

export async function emitRepoDeclarationGraph({
  repository: hostRepository,
  output,
  roots: relativeRoots,
  compilerOptions,
  globalDeclarations,
  relocateReference,
  outputPath = (path) => path,
}: {
  repository: string
  output: string
  roots: readonly string[]
  compilerOptions?: (options: CompilerOptions) => CompilerOptions
  globalDeclarations?: ReadonlySet<string>
  relocateReference?: (
    file: string,
    specifier: string,
    resolved?: string,
  ) => string | undefined
  // where a repo-relative declaration lands under output
  outputPath?: (path: string) => string
}) {
  // the compiler names every file in its `/` form, so the graph keys files that way too
  const repository = posixSeparators(hostRepository)
  const repositoryPath = (file: string) => posixSeparators(relative(repository, file))
  const api = createCompilerAPI({
    cwd: repository,
    fs: {
      fileExists: serverFS.useOS,
      directoryExists: serverFS.useOS,
      readFile: serverFS.useOS,
      getAccessibleEntries: serverFS.useOS,
      realpath: serverFS.useOS,
      stat: serverFS.useOS,
      writeFile: serverFS.noop,
      removeFile: serverFS.noop,
    },
  })
  const config = await api.parseConfigFile(join(repository, 'tsconfig.json'))
  const options = {
    ...(compilerOptions?.(config.options) ?? config.options),
    noEmit: false,
    noCheck: true,
    declaration: true,
    emitDeclarationOnly: true,
    declarationMap: false,
    removeComments: true,
    allowJs: true,
  }
  const resolver = await api.createModuleResolver(options)
  const roots = relativeRoots.map((file) => posixSeparators(join(repository, file)))
  let snapshot: Snapshot = await api.createSnapshot({
    createPrograms: [{ rootFiles: roots, compilerOptions: options }],
  })
  const initialProgram = snapshot.operation.createdPrograms?.[0]
  if (!initialProgram) throw new Error('missing declaration program')
  let program = initialProgram
  const declarationExtension = /\.d\.[cm]?ts$/
  const expandedRoots = new Set(roots)
  for (const file of await program.getSourceFileNames()) {
    if (
      file.startsWith(repository + '/') &&
      !file.includes('/node_modules/') &&
      !declarationExtension.test(file)
    )
      expandedRoots.add(file)
  }
  if (expandedRoots.size !== roots.length) {
    const expanded = await snapshot.update({
      reconfigurePrograms: [
        { id: program.id, rootFiles: [...expandedRoots], compilerOptions: options },
      ],
    })
    const next = expanded.getProgram(program.id)
    if (!next) throw new Error('missing expanded runtime declaration program')
    await snapshot.dispose()
    snapshot = expanded
    program = next
  }
  const outputs = new Map<string, string>()
  const visited = new Set(roots)
  let pending = [...visited]
  const resolutions = new Map<string, Promise<string | null>>()
  function resolveImport(specifier: string, directory: string): Promise<string | null> {
    if (specifier.startsWith('node:')) return Promise.resolve(null)
    const key = `${directory}\0${specifier}`
    let cached = resolutions.get(key)
    if (!cached) {
      cached = resolver
        .resolveModuleName(specifier, directory, undefined, { snapshot })
        .then(({ resolvedModule }) =>
          resolvedModule
            ? posixSeparators(realpathSync(resolvedModule.resolvedFileName))
            : null,
        )
      resolutions.set(key, cached)
    }
    return cached
  }
  const declarationPath = (file: string) => {
    const path = outputPath(repositoryPath(file))
    return join(
      output,
      declarationExtension.test(path)
        ? path
        : path.replace(/\.(?:[cm]?[jt]sx?)$/, '.d.ts'),
    )
  }
  async function emit(file: string, text: string): Promise<void> {
    const target = declarationPath(file)
    const directory = dirname(file)
    // the runtime owns its global augmentations. this interface closure must
    // not install a second copy alongside the canonical source/global package.
    const declaration = parseDeclaration(text, file)
    const replacements: { start: number; end: number; text: string }[] = []
    for (let index = declaration.body.length - 1; index >= 0; index--) {
      const node = declaration.body[index]
      if (
        (node.type === 'TSModuleDeclaration' &&
          node.global &&
          !globalDeclarations?.has(repositoryPath(file))) ||
        (node.type === 'ImportDeclaration' &&
          node.specifiers.length === 0 &&
          node.source.value.endsWith('.css'))
      ) {
        replacements.push({ start: node.start, end: node.end, text: '' })
        declaration.body.splice(index, 1)
      }
    }
    const references: {
      specifier: string
      start: number
      end: number
      path?: boolean
    }[] = []
    function addReference(node: { value: unknown; start: number; end: number }) {
      if (typeof node.value === 'string')
        references.push({ specifier: node.value, start: node.start, end: node.end })
    }
    // inferred literal types can carry an entire embedded program into a .d.ts.
    // executable source constants must declare their string contract explicitly.
    new Visitor({
      ImportDeclaration({ source }) {
        addReference(source)
      },
      ExportAllDeclaration({ source }) {
        addReference(source)
      },
      ExportNamedDeclaration({ source }) {
        if (source) addReference(source)
      },
      TSImportType({ source }) {
        addReference(source)
      },
      TSExternalModuleReference({ expression }) {
        addReference(expression)
      },
      Literal(node) {
        if (
          typeof node.value === 'string' &&
          /[\r\n]/.test(node.value) &&
          /\S/.test(node.value)
        )
          throw new Error(`embedded source in runtime declaration ${file}`)
      },
    }).visit(declaration)
    for (const match of text.matchAll(
      /^\s*\/\/\/\s*<reference\s+(path|types)\s*=\s*(["'])(.*?)\2\s*\/>/gm,
    )) {
      const literal = match[2] + match[3] + match[2]
      const start = match.index + match[0].indexOf(literal)
      references.push({
        specifier: match[3],
        start,
        end: start + literal.length,
        path: match[1] === 'path',
      })
    }
    const resolvedDependencies = await Promise.all(
      references.map(({ specifier, path: isPath }) =>
        isPath
          ? Promise.resolve(posixSeparators(realpathSync(resolve(directory, specifier))))
          : resolveImport(specifier, directory),
      ),
    )
    for (let index = 0; index < references.length; index++) {
      const { specifier, start, end, path: isPath } = references[index]!
      const dependency = resolvedDependencies[index] ?? null
      let path = relocateReference?.(
        repositoryPath(file),
        specifier,
        dependency ?? undefined,
      )
      if (!path) {
        if (
          !dependency ||
          !dependency.startsWith(repository + '/') ||
          dependency.includes('/node_modules/')
        )
          continue
        if (!visited.has(dependency)) {
          pending.push(dependency)
          visited.add(dependency)
        }
        path = declarationPath(dependency)
      }
      const local = posixSeparators(relative(dirname(target), path))
      const relativePath = isPath ? local : local.replace(/\.d\.([cm]?)ts$/, '.$1js')
      const next = relativePath.startsWith('.') ? relativePath : './' + relativePath
      replacements.push({ start, end, text: JSON.stringify(next) })
    }
    for (const edit of replacements.sort((a, b) => b.start - a.start))
      text = text.slice(0, edit.start) + edit.text + text.slice(edit.end)
    outputs.set(target, text)
  }
  try {
    while (pending.length) {
      const wave = pending
      pending = []
      const sources = wave.filter((file) => !declarationExtension.test(file))
      const declarations = new Map<string, string>()
      if (sources.length) {
        const result = await program.getDeclarationEmit(sources)
        if (result.emitSkipped || result.diagnostics.length)
          throw new Error(
            `cannot emit declarations:\n${formatDiagnostics(result.diagnostics, api)}`,
          )
        for (const file of result.outputFiles.values())
          if (file.sourceFileName) declarations.set(file.sourceFileName, file.text)
      }
      await Promise.all(
        wave.map((file) => {
          const text = declarationExtension.test(file)
            ? readFileSync(file, 'utf8')
            : declarations.get(file)
          if (text === undefined) throw new Error(`missing runtime declaration ${file}`)
          return emit(file, text)
        }),
      )
      if (pending.length > 1) pending.sort()
    }
    const files = writeDeclarations(output, outputs).sort()
    const inputList = [...visited].sort()
    return { files, inputs: inputList }
  } finally {
    await snapshot.dispose()
    await resolver.dispose()
    await api.close()
  }
}
