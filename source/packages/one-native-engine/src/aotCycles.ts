import { SourceEdits } from '@one/bundler/source-edits'
import {
  applySourceEdits,
  forEachBinding,
  importedName,
  prependModuleStatements,
  type SourceSyntax,
} from '../../one-bundler/src/sourceSyntax'
import { aotTypeImports, prepareAotCycle } from './aotCycleTypes'
import type { NativeAotModule } from './types'
import type { ImportDeclarationSpecifier, Node } from '@one/bundler/oxc'

type Dependency = {
  name: string
  members: Set<string | null>
  namespaces: string[]
  star: boolean
  used: boolean
}

type ImportBinding = {
  dependency: Dependency
  member: string | null
}

function reference({ dependency, member }: ImportBinding) {
  dependency.used = true
  const value = dependency.name + (dependency.star ? '' : '()')
  return member === null ? value : `${value}[${JSON.stringify(member)}]`
}

function exportGetter(name: string, value: string) {
  return `Object.defineProperty(exports, ${name}, { enumerable: true, get: () => ${value} });`
}

function symbolEdit(
  edit: SourceEdits,
  syntax: SourceSyntax,
  node: Node & { name: string },
  value: string,
) {
  const parent = syntax.parent(node)
  const property =
    parent?.type === 'AssignmentPattern' && parent.left === node
      ? syntax.parent(parent)
      : parent
  const text =
    property?.type === 'Property' && property.shorthand
      ? `${JSON.stringify(node.name)}: ${value}`
      : value
  edit.overwrite(node.start, node.end, text)
}

function isModuleThis(syntax: SourceSyntax, node: Node) {
  let child = node
  for (let parent = syntax.parent(child); parent; parent = syntax.parent(child)) {
    if (
      parent.type === 'FunctionDeclaration' ||
      parent.type === 'FunctionExpression' ||
      parent.type === 'StaticBlock' ||
      ((parent.type === 'PropertyDefinition' || parent.type === 'AccessorProperty') &&
        parent.value === child)
    )
      return false
    child = parent
  }
  return true
}

function lowerCycle(module: NativeAotModule) {
  const { file, loaded, syntax } = prepareAotCycle(module)
  const source = loaded.contents
  const edit = new SourceEdits(source)
  const imports = new Map<Node, ImportBinding>()
  const dependencies = new Map<string, Dependency>()
  const localExports = new Map<string, string[]>()
  const initial = new Map<string, string | ImportBinding | undefined>()
  const types: string[] = []
  const exported = (name: string) => `exports[${JSON.stringify(name)}]`
  const assign = (names: string[]) => names.map((name) => `${exported(name)} = `).join('')
  let hasExports = false

  function dependency(source: string) {
    let group = dependencies.get(source)
    if (!group) {
      group = {
        name: syntax.uid('imported'),
        members: new Set(),
        namespaces: [],
        star: false,
        used: false,
      }
      dependencies.set(source, group)
    }
    return group
  }

  function localExport(local: string, name: string) {
    const names = localExports.get(local) ?? []
    names.push(name)
    localExports.set(local, names)
  }

  const renamed = new Map<string, string>()
  for (const name of ['exports', 'module', 'require', '__filename', '__dirname']) {
    const binding = syntax.top.bindings.get(name)
    if (!binding || binding.declaration.type.startsWith('Import')) continue
    const replacement = syntax.uid(name)
    renamed.set(name, replacement)
    symbolEdit(edit, syntax, binding.identifier, replacement)
    for (const other of binding.redeclarations ?? [])
      symbolEdit(edit, syntax, other, replacement)
  }

  for (const node of syntax.program.body) {
    if (node.type === 'ImportDeclaration') {
      const typeSpecifiers: ImportDeclarationSpecifier[] = []
      if (node.importKind !== 'type' && !node.specifiers.length)
        dependency(node.source.value)
      for (const item of node.specifiers) {
        const binding = syntax.top.bindings.get(item.local.name)!
        const explicitType =
          node.importKind === 'type' ||
          (item.type === 'ImportSpecifier' && item.importKind === 'type')
        if (explicitType || binding.references.some((ref) => syntax.typeOnly.has(ref)))
          typeSpecifiers.push(item)
        if (
          explicitType ||
          (loaded.loader === 'ts' &&
            !binding.references.some((ref) => !syntax.typeOnly.has(ref)))
        )
          continue
        const group = dependency(node.source.value)
        const member =
          item.type === 'ImportNamespaceSpecifier'
            ? null
            : item.type === 'ImportDefaultSpecifier'
              ? 'default'
              : importedName(item.imported)!
        group.members.add(member)
        imports.set(item, { dependency: group, member })
      }
      types.push(...aotTypeImports(source, node.source.value, typeSpecifiers))
      edit.remove(node.start, node.end)
    } else if (node.type === 'ExportNamedDeclaration') {
      hasExports = true
      const { declaration } = node
      if (declaration) {
        if (declaration.type === 'VariableDeclaration') {
          for (const item of declaration.declarations)
            forEachBinding(item.id, ({ name }) => localExport(name, name))
        } else if (
          (declaration.type === 'FunctionDeclaration' ||
            declaration.type === 'ClassDeclaration') &&
          declaration.id
        ) {
          const { name } = declaration.id
          localExport(name, name)
        }
        edit.remove(node.start, declaration.start)
      } else {
        const group = node.source && dependency(node.source.value)
        for (const specifier of node.specifiers) {
          const local = importedName(specifier.local)!
          const name = importedName(specifier.exported)!
          if (group) {
            group.members.add(local)
            initial.set(name, { dependency: group, member: local })
          } else {
            localExport(local, name)
          }
        }
        edit.remove(node.start, node.end)
      }
    } else if (node.type === 'ExportAllDeclaration') {
      hasExports = true
      const group = dependency(node.source.value)
      if (node.exported) {
        const name = importedName(node.exported)!
        group.members.add(null)
        group.namespaces.push(name)
        initial.set(name, undefined)
      } else {
        group.star = true
      }
      edit.remove(node.start, node.end)
    } else if (node.type === 'ExportDefaultDeclaration') {
      hasExports = true
      const declaration = node.declaration
      if (
        (declaration.type === 'FunctionDeclaration' ||
          declaration.type === 'ClassDeclaration') &&
        declaration.id
      ) {
        localExport(declaration.id.name, 'default')
        edit.remove(node.start, declaration.start)
      } else {
        const name = syntax.uid('default')
        if (declaration.type === 'FunctionDeclaration') {
          const gap = String.raw`(?:\s|\/\*[\s\S]*?\*\/|\/\/[^\r\n]*)*`
          const prefix = new RegExp(`^(?:async${gap})?function${gap}\\*?`)
          const end =
            declaration.start + source.slice(declaration.start).match(prefix)![0].length
          edit.remove(node.start, declaration.start)
          edit.appendLeft(end, ` ${name}`)
          initial.set('default', name)
        } else {
          edit.overwrite(node.start, declaration.start, `const ${name} = `)
          edit.appendLeft(node.end, `\n;${exported('default')} = ${name};`)
          initial.set('default', undefined)
        }
      }
    }
  }

  const setters = new Map<string, string>()
  const assigned = syntax.uid('assigned')
  const value = syntax.uid('value')
  for (const [local, names] of localExports) {
    const binding = syntax.top.bindings.get(local)
    if (!binding) throw new Error(`${file}: unknown export ${local}`)
    const { declaration } = binding
    const imported = imports.get(declaration)
    if (imported) {
      for (const name of names) {
        if (imported.member === null) {
          imported.dependency.namespaces.push(name)
          initial.set(name, undefined)
        } else {
          initial.set(name, imported)
        }
      }
      continue
    }
    const identifier = renamed.get(local) ?? local
    for (const name of names)
      initial.set(
        name,
        declaration.type === 'FunctionDeclaration' ? identifier : undefined,
      )
    if (declaration.type === 'VariableDeclarator') {
      const parent = syntax.parent(declaration)
      const init = declaration.init
      if (
        declaration.id.type === 'Identifier' &&
        init &&
        init.type !== 'ArrowFunctionExpression' &&
        !(init.type === 'FunctionExpression' && !init.id) &&
        !(init.type === 'ClassExpression' && !init.id)
      ) {
        edit.appendLeft(init.start, `(${assign(names)}`)
        edit.prependRight(init.end, ')')
      } else if (
        init ||
        (parent?.type === 'VariableDeclaration' && parent.kind !== 'var')
      ) {
        edit.appendLeft(parent!.end, `\n;${assign(names)}${identifier};`)
      }
    } else if (
      declaration.type === 'ClassDeclaration' ||
      declaration.type === 'TSImportEqualsDeclaration'
    ) {
      edit.appendLeft(declaration.end, `\n;${assign(names)}${identifier};`)
    }
    if (binding.written) {
      // use setters only at write sites so commonjs reads still see writable data exports.
      const key = `[${JSON.stringify(local)}]`
      const annotation = loaded.loader === 'ts' ? `: typeof ${identifier}` : ''
      setters.set(
        local,
        `get ${key}() { return ${identifier}; }, set ${key}(${value}${annotation}) { ${identifier} = ${value}; ${assign(names)}${identifier}; }`,
      )
    }
  }

  for (const ref of syntax.reads) {
    if (syntax.parent(ref)?.type === 'ExportSpecifier') continue
    const binding = syntax.binding(ref, ref.name)
    if (binding?.scope !== syntax.top) continue
    const imported = imports.get(binding.declaration)
    const written = syntax.writes.has(ref)
    if (imported && !syntax.typeOnly.has(ref)) {
      if (written) {
        const key = `[${JSON.stringify(ref.name)}]`
        if (!setters.has(ref.name)) {
          setters.set(
            ref.name,
            `get ${key}() { return ${reference(imported)}; }, set ${key}(${value}) { throw new Error(${JSON.stringify(`"${ref.name}" is read-only.`)}); }`,
          )
        }
        symbolEdit(edit, syntax, ref, assigned + key)
      } else {
        const expression = reference(imported)
        symbolEdit(
          edit,
          syntax,
          ref,
          imported.member === null ? `(${expression})` : `(0, ${expression})`,
        )
      }
    } else {
      const replacement =
        written && setters.has(ref.name)
          ? `${assigned}[${JSON.stringify(ref.name)}]`
          : renamed.get(ref.name)
      if (replacement) symbolEdit(edit, syntax, ref, replacement)
    }
  }
  for (const node of syntax.nodes)
    if (node.type === 'ThisExpression' && isModuleThis(syntax, node))
      edit.overwrite(node.start, node.end, '(void 0)')

  const header = ['"use strict";', ...types]
  if (hasExports)
    header.push('Object.defineProperty(exports, "__esModule", { value: true });')
  // initialize exports before anything can reenter the module through an eager require.
  for (const name of [...initial.keys()].sort()) {
    if (name === '__esModule') throw new Error(`${file}: cannot export __esModule`)
    const init = initial.get(name)
    if (init && typeof init !== 'string') {
      header.push(exportGetter(JSON.stringify(name), reference(init)))
    } else if (name === '__proto__') {
      header.push(
        `Object.defineProperty(exports, "__proto__", { enumerable: true, writable: true, value: ${init ?? 'void 0'} });`,
      )
    } else {
      header.push(`${exported(name)} = ${init ?? 'void 0'};`)
    }
  }
  if (setters.size)
    header.push(`const ${assigned} = { ${[...setters.values()].join(', ')} };`)

  const defaultInterop = syntax.uid('defaultImport')
  const namespaceInterop = syntax.uid('namespaceImport')
  let hasDefaults = false
  let hasNamespaces = false
  for (const [from, group] of dependencies) {
    if (!group.star && group.members.size && !group.used && !group.namespaces.length)
      continue
    const required = `require(${JSON.stringify(from)})`
    const wildcard =
      group.members.has(null) ||
      (group.members.has('default') && (group.star || group.members.size > 1))
    let load = required
    if (wildcard) {
      hasNamespaces = true
      load = `${namespaceInterop}(${required})`
    } else if (group.members.has('default')) {
      hasDefaults = true
      load = `${defaultInterop}(${required})`
    }
    if (group.star) header.push(`var ${group.name} = ${load};`)
    else if (!group.members.size) header.push(`${load};`)
    else {
      // memoize successful requires at their first read, like metro's inline requires.
      header.push(
        `function ${group.name}() { const data = ${load}; ${group.name} = () => data; return data; }`,
      )
    }

    for (const name of group.namespaces) {
      const imported = reference({ dependency: group, member: null })
      header.push(
        group.star
          ? `${exported(name)} = ${imported};`
          : exportGetter(JSON.stringify(name), imported),
      )
    }
    if (group.star) {
      const explicit = initial.size
        ? `${JSON.stringify([...initial.keys()])}.includes(key) || `
        : ''
      header.push(`for (const key of Object.keys(${group.name})) {
  if (key === "default" || key === "__esModule" || ${explicit}(key in exports && exports[key] === ${group.name}[key])) continue;
  ${exportGetter('key', `${group.name}[key]`)}
}`)
    }
  }

  if (hasDefaults)
    header.push(
      `function ${defaultInterop}(value) { return value && value.__esModule ? value : { default: value }; }`,
    )
  if (hasNamespaces) {
    const cache = syntax.uid('namespaces')
    header.push(`var ${cache};
function ${namespaceInterop}(value) {
  if (value && value.__esModule) return value;
  const namespace = { __proto__: null, default: value };
  if (value === null || (typeof value !== "object" && typeof value !== "function")) return namespace;
  ${cache} ||= new WeakMap();
  if (${cache}.has(value)) return ${cache}.get(value);
  ${cache}.set(value, namespace);
  for (const key of Object.keys(value)) {
    if (key === "default") continue;
    const descriptor = Object.getOwnPropertyDescriptor(value, key);
    if (descriptor?.get || descriptor?.set) Object.defineProperty(namespace, key, descriptor);
    else namespace[key] = value[key];
  }
  return namespace;
}`)
  }
  prependModuleStatements(edit, syntax, header.join('\n') + '\n')
  return {
    ...module,
    ...applySourceEdits(loaded, file, edit),
    loader: loaded.loader,
    format: 'cjs',
  } satisfies NativeAotModule
}

export function normalizeNativeAotCycles(modules: NativeAotModule[]) {
  const slots = new Map(modules.map((module, index) => [module.id, index]))
  const edges = new Map(
    modules.map((module) => [
      module.id,
      Object.values(module.dependencies).filter((target) => slots.has(target)),
    ]),
  )
  for (const cycle of stronglyConnected(edges)) {
    const members = cycle.map((id) => slots.get(id)!)
    if (!members.some((index) => modules[index].format === 'cjs')) continue
    for (const index of members) {
      const module = modules[index]
      if (module.format !== 'cjs' && module.loader !== 'json')
        modules[index] = lowerCycle(module)
    }
  }
}
// tarjan's strongly connected components with more than one member, iteratively
function stronglyConnected(edges: Map<string, string[]>) {
  const index = new Map<string, number>(),
    low = new Map<string, number>(),
    stack: string[] = [],
    onStack = new Set<string>(),
    cycles: string[][] = []
  for (const root of edges.keys()) {
    if (index.has(root)) continue
    const work: [string, number][] = [[root, 0]]
    while (work.length) {
      const frame = work[work.length - 1]
      const [node, next] = frame
      if (next === 0) {
        index.set(node, index.size)
        low.set(node, index.get(node)!)
        stack.push(node)
        onStack.add(node)
      }
      const targets = edges.get(node) ?? []
      if (next < targets.length) {
        frame[1]++
        const target = targets[next]
        if (!index.has(target)) work.push([target, 0])
        else if (onStack.has(target))
          low.set(node, Math.min(low.get(node)!, index.get(target)!))
        continue
      }
      work.pop()
      if (work.length) {
        const parent = work[work.length - 1][0]
        low.set(parent, Math.min(low.get(parent)!, low.get(node)!))
      }
      if (low.get(node) === index.get(node)) {
        const cycle: string[] = []
        let member: string
        do {
          member = stack.pop()!
          onStack.delete(member)
          cycle.push(member)
        } while (member !== node)
        if (cycle.length > 1) cycles.push(cycle)
      }
    }
  }
  return cycles
}
