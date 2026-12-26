import {
  oxcErrorText,
  parseSync,
  visitorKeys,
  type CallExpression,
  type ImportDeclaration,
  type Node,
  type ObjectExpression,
} from './oxc'
import { SourceEdits } from './sourceEdits'
import { composeSourceMaps } from './sourceMap'
import type { LoadedModule } from './types'

type Scope = {
  parent?: Scope
  functionScope: boolean
  bindings: Map<string, Binding>
}

type Binding = {
  declaration: Node
  scope: Scope
  identifier: Node & { name: string }
  redeclarations?: (Node & { name: string })[]
  references: Node[]
  written: boolean
}

function astNode(value: unknown): value is Node {
  return (
    typeof value === 'object' &&
    value !== null &&
    'type' in value &&
    typeof value.type === 'string' &&
    Object.hasOwn(visitorKeys, value.type)
  )
}

export function forEachBinding(
  node: Node | null,
  visit: (node: Node & { name: string }) => void,
) {
  forEachTarget(node, (target) => {
    if (target.type === 'Identifier') visit(target)
  })
}

function forEachTarget(
  node: Node | null,
  visit: (node: Extract<Node, { type: 'Identifier' | 'MemberExpression' }>) => void,
) {
  switch (node?.type) {
    case 'Identifier':
    case 'MemberExpression':
      visit(node)
      break
    case 'ArrayPattern':
      for (const item of node.elements) forEachTarget(item, visit)
      break
    case 'ObjectPattern':
      for (const property of node.properties)
        forEachTarget(property.type === 'Property' ? property.value : property, visit)
      break
    case 'AssignmentPattern':
      forEachTarget(node.left, visit)
      break
    case 'RestElement':
      forEachTarget(node.argument, visit)
      break
    case 'TSParameterProperty':
      forEachTarget(node.parameter, visit)
      break
    case 'ParenthesizedExpression':
    case 'ChainExpression':
    case 'TSAsExpression':
    case 'TSSatisfiesExpression':
    case 'TSNonNullExpression':
    case 'TSTypeAssertion':
      forEachTarget(node.expression, visit)
      break
  }
}

function hasParameterExpression(node: Node): boolean {
  switch (node.type) {
    case 'AssignmentPattern':
      return true
    case 'ObjectPattern':
      return node.properties.some((item) =>
        item.type === 'Property'
          ? item.computed || hasParameterExpression(item.value)
          : hasParameterExpression(item.argument),
      )
    case 'ArrayPattern':
      return node.elements.some((item) => item && hasParameterExpression(item))
    case 'RestElement':
      return hasParameterExpression(node.argument)
    case 'TSParameterProperty':
      return hasParameterExpression(node.parameter)
    default:
      return false
  }
}

function createsBlock(node: Node) {
  return (
    node.type === 'BlockStatement' ||
    node.type === 'ForStatement' ||
    node.type === 'ForOfStatement' ||
    node.type === 'ForInStatement' ||
    node.type === 'CatchClause' ||
    node.type === 'SwitchStatement' ||
    node.type === 'StaticBlock' ||
    node.type === 'TSModuleBlock'
  )
}

function isReference(node: Node, parent: Node, key: string) {
  if (node.type === 'JSXIdentifier')
    return (
      (parent.type === 'JSXMemberExpression' && key === 'object') ||
      ((parent.type === 'JSXOpeningElement' || parent.type === 'JSXClosingElement') &&
        /^[A-Z_$]/.test(node.name))
    )
  if (node.type !== 'Identifier') return false
  switch (parent.type) {
    case 'ImportSpecifier':
    case 'ImportDefaultSpecifier':
    case 'ImportNamespaceSpecifier':
    case 'MetaProperty':
    case 'BreakStatement':
    case 'ContinueStatement':
    case 'LabeledStatement':
    case 'TSImportEqualsDeclaration':
      return false
    case 'ExportSpecifier':
      return key === 'local' && parent.exportKind !== 'type'
    case 'MemberExpression':
      return key === 'object' || parent.computed
    case 'Property':
    case 'PropertyDefinition':
    case 'MethodDefinition':
    case 'AccessorProperty':
    case 'TSAbstractPropertyDefinition':
    case 'TSAbstractMethodDefinition':
      return key !== 'key' || parent.computed
    case 'TSEnumMember':
      return key !== 'id'
    case 'TSQualifiedName':
      return key === 'left'
    default:
      return true
  }
}

function syntaxFor(file: string, source: string, loader?: LoadedModule['loader']) {
  const lang =
    loader === 'js' || loader === 'jsx'
      ? 'jsx'
      : loader === 'ts' || loader === 'tsx'
        ? loader
        : undefined
  const parsed = parseSync(file, source, lang ? { lang } : undefined)
  if (parsed.errors.length)
    throw new Error(`${file}:${oxcErrorText(source, parsed.errors)}`)
  const { program } = parsed
  const parents = new WeakMap<Node, Node>()
  const scopes = new WeakMap<Node, Scope>()
  const typeOnly = new WeakSet<Node>()
  const declarations = new WeakSet<Node>()
  const names = new Set<string>()
  const references: (Node & { name: string })[] = []
  const writes = new Set<Node>()
  const markWrite = (target: Node) => writes.add(target)
  const calls: CallExpression[] = []
  const objects: ObjectExpression[] = []
  const imports: ImportDeclaration[] = []
  const nodes: Node[] = []
  const top: Scope = { functionScope: true, bindings: new Map() }

  function define(scope: Scope, pattern: Node | null, declaration: Node) {
    forEachBinding(pattern, (identifier) => {
      declarations.add(identifier)
      const binding = scope.bindings.get(identifier.name)
      if (binding) (binding.redeclarations ??= []).push(identifier)
      else {
        scope.bindings.set(identifier.name, {
          scope,
          declaration,
          identifier,
          references: [],
          written: false,
        })
      }
    })
  }

  function walk(node: Node, scope: Scope, parent?: Node, key = '', inType = false) {
    if (parent) parents.set(node, parent)
    nodes.push(node)
    const enclosing = scope
    let functionBody: Scope | undefined
    switch (node.type) {
      case 'FunctionDeclaration':
        if (!node.declare && node.body) define(scope, node.id, node)
        break
      case 'ClassDeclaration':
        if (!node.declare) define(scope, node.id, node)
        break
    }
    if (
      node.type === 'FunctionDeclaration' ||
      node.type === 'FunctionExpression' ||
      node.type === 'ArrowFunctionExpression'
    ) {
      scope = { parent: scope, functionScope: true, bindings: new Map() }
      if (node.type === 'FunctionExpression') define(scope, node.id, node)
      for (const param of node.params) define(scope, param, node)
      if (node.params.some(hasParameterExpression))
        functionBody = { parent: scope, functionScope: true, bindings: new Map() }
    } else if (node.type === 'ClassDeclaration' || node.type === 'ClassExpression') {
      scope = { parent: scope, functionScope: false, bindings: new Map() }
      if (node.type === 'ClassExpression') define(scope, node.id, node)
    } else if (createsBlock(node)) {
      scope = {
        parent: scope,
        functionScope: node.type === 'StaticBlock',
        bindings: new Map(),
      }
      if (node.type === 'CatchClause') define(scope, node.param, node)
    }
    scopes.set(node, scope)

    switch (node.type) {
      case 'VariableDeclaration': {
        let owner = scope
        if (node.kind === 'var')
          while (!owner.functionScope && owner.parent) owner = owner.parent
        if (!node.declare)
          for (const item of node.declarations) define(owner, item.id, item)
        break
      }
      case 'TSEnumDeclaration':
      case 'TSModuleDeclaration':
      case 'TSImportEqualsDeclaration':
        define(scope, node.id, node)
        break
      case 'ImportDeclaration':
        imports.push(node)
        for (const item of node.specifiers) define(scope, item.local, item)
        break
      case 'CallExpression':
        calls.push(node)
        break
      case 'ObjectExpression':
        objects.push(node)
        break
      case 'AssignmentExpression':
      case 'ForOfStatement':
      case 'ForInStatement':
        forEachTarget(node.left, markWrite)
        break
      case 'UpdateExpression':
        forEachTarget(node.argument, markWrite)
        break
      case 'UnaryExpression':
        if (node.operator === 'delete') forEachTarget(node.argument, markWrite)
        break
    }

    if (node.type === 'Identifier' || node.type === 'JSXIdentifier') {
      names.add(node.name)
      if (inType) typeOnly.add(node)
      if (parent && isReference(node, parent, key)) references.push(node)
    }

    for (const childKey of visitorKeys[node.type]) {
      const value: unknown = Reflect.get(node, childKey)
      const childScope =
        node.type === 'SwitchStatement' && childKey === 'discriminant'
          ? enclosing
          : childKey === 'body' && functionBody
            ? functionBody
            : scope
      const typeChild =
        inType ||
        childKey === 'typeAnnotation' ||
        childKey === 'typeArguments' ||
        childKey === 'typeParameters' ||
        childKey === 'returnType' ||
        (node.type === 'TSTypeQuery' && childKey === 'exprName') ||
        node.type === 'TSInterfaceDeclaration' ||
        node.type === 'TSTypeAliasDeclaration' ||
        node.type === 'TSDeclareFunction' ||
        (node.type === 'ExportNamedDeclaration' && node.exportKind === 'type')
      if (Array.isArray(value)) {
        for (const item of value)
          if (astNode(item)) walk(item, childScope, node, childKey, typeChild)
      } else if (astNode(value)) walk(value, childScope, node, childKey, typeChild)
    }
  }

  function binding(node: Node, name: string) {
    for (let scope = scopes.get(node); scope; scope = scope.parent) {
      const entry = scope.bindings.get(name)
      if (entry) return entry
    }
  }

  walk(program, top)
  const reads = references.filter((node) => {
    if (declarations.has(node)) return false
    const parent = parents.get(node)
    const exportDeclaration = parent?.type === 'ExportSpecifier' && parents.get(parent)
    if (
      exportDeclaration &&
      exportDeclaration.type === 'ExportNamedDeclaration' &&
      exportDeclaration.source
    )
      return false
    const entry = binding(node, node.name)
    if (entry) {
      entry.references.push(node)
      if (writes.has(node)) entry.written = true
    }
    return true
  })

  return {
    parsed,
    program,
    top,
    calls,
    objects,
    imports,
    nodes,
    reads,
    writes,
    typeOnly,
    parent: (node: Node) => parents.get(node),
    binding,
    uid(base: string) {
      let name = '_' + base
      for (let index = 2; names.has(name); index++) name = '_' + base + index
      names.add(name)
      return name
    },
  }
}

export type SourceSyntax = ReturnType<typeof syntaxFor>

const analyzed = new WeakMap<
  LoadedModule,
  { file: string; source: string; syntax: SourceSyntax }
>()

export function analyzeSource(module: LoadedModule, file: string, source: string) {
  const previous = analyzed.get(module)
  if (previous?.file === file && previous.source === source) return previous.syntax
  const syntax = syntaxFor(file, source, module.loader)
  analyzed.set(module, { file, source, syntax })
  return syntax
}

export function importedName(node: Node) {
  if (node.type === 'Identifier') return node.name
  if (node.type === 'Literal' && typeof node.value === 'string') return node.value
}

export function prependModuleStatements(
  edit: SourceEdits,
  syntax: SourceSyntax,
  text: string,
) {
  const directives = syntax.program.body.filter(
    (statement) =>
      statement.type === 'ExpressionStatement' && typeof statement.directive === 'string',
  )
  const anchor = directives.at(-1)?.end ?? syntax.program.hashbang?.end ?? 0
  if (anchor) edit.appendLeft(anchor, '\n' + text)
  else edit.prepend(text)
}

export function replaceModuleSource(
  module: LoadedModule,
  contents: string,
  sourceMap: () => string | undefined,
) {
  let generate: typeof sourceMap | undefined = sourceMap
  let map: string | undefined
  return {
    contents,
    loader: module.loader,
    watchFiles: module.watchFiles,
    watchDirectories: module.watchDirectories,
    get map() {
      if (generate) {
        map = generate()
        generate = undefined
      }
      return map
    },
  } satisfies LoadedModule
}

export function applySourceEdits(module: LoadedModule, file: string, edit: SourceEdits) {
  return replaceModuleSource(module, edit.toString(), () => {
    const map = edit
      .generateMap({ source: file, includeContent: true, hires: 'boundary' })
      .toString()
    return composeSourceMaps(map, module.map)
  })
}
