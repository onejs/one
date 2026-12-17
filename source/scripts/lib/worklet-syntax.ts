import {
  type Node,
  child,
  childNodes,
  children,
  expressionWrappers,
  functionTypes,
  isNode,
  isTypeNode,
  text,
  visit,
} from '../../packages/one-bundler/src/syntaxTree'

// scope analysis and type erasure over Bun's typed ESTree, for the worklet passes.
export type { Node } from '../../packages/one-bundler/src/syntaxTree'
export {
  child,
  children,
  functionTypes,
  isNode,
  parseProgram,
  text,
  visit,
} from '../../packages/one-bundler/src/syntaxTree'

export type ScopeKind = 'program' | 'function' | 'block' | 'for' | 'catch' | 'class'

export type Scope = {
  node: Node
  kind: ScopeKind
  parent?: Scope
  bindings: Map<string, Binding>
}

export type Binding = {
  name: string
  kind: 'var' | 'let' | 'const' | 'function' | 'class' | 'param' | 'import' | 'local'
  scope: Scope
  id: Node
  // the VariableDeclarator, FunctionDeclaration or ClassDeclaration that declares it
  declaration?: Node
  writes: Node[]
}

export type Ref = {
  node: Node
  name: string
  scope: Scope
  binding: Binding | undefined
  jsx: boolean
}

export type Analysis = {
  program: Node
  refs: Ref[]
  scopes: Map<Node, Scope>
  parents: Map<Node, Node>
  resolve(scope: Scope, name: string): Binding | undefined
  // innermost scope around a node
  scopeAt(node: Node): Scope
}

function patternIds(pattern: Node | undefined, ids: Node[] = []): Node[] {
  if (!pattern) return ids
  switch (pattern.type) {
    case 'Identifier':
      ids.push(pattern)
      break
    case 'ObjectPattern':
      for (const property of children(pattern, 'properties'))
        patternIds(
          property.type === 'RestElement'
            ? child(property, 'argument')
            : child(property, 'value'),
          ids,
        )
      break
    case 'ArrayPattern': {
      const elements = pattern.elements
      if (Array.isArray(elements))
        for (const element of elements) if (isNode(element)) patternIds(element, ids)
      break
    }
    case 'RestElement':
      patternIds(child(pattern, 'argument'), ids)
      break
    case 'AssignmentPattern':
      patternIds(child(pattern, 'left'), ids)
      break
    case 'TSParameterProperty':
      patternIds(child(pattern, 'parameter'), ids)
      break
  }
  return ids
}

export function analyze(program: Node): Analysis {
  const refs: Ref[] = []
  const scopes = new Map<Node, Scope>()
  const parents = new Map<Node, Node>()
  let scope: Scope = { node: program, kind: 'program', bindings: new Map() }
  scopes.set(program, scope)

  const resolve = (from: Scope, name: string) => {
    for (let current: Scope | undefined = from; current; current = current.parent) {
      const binding = current.bindings.get(name)
      if (binding) return binding
    }
  }

  const declare = (into: Scope, id: Node, kind: Binding['kind'], declaration?: Node) => {
    const name = text(id, 'name')
    if (name === undefined || into.bindings.has(name)) return
    into.bindings.set(name, { name, kind, scope: into, id, declaration, writes: [] })
  }

  const variableIds = (declaration: Node, into: Scope, kind: Binding['kind']) => {
    for (const declarator of children(declaration, 'declarations'))
      for (const id of patternIds(child(declarator, 'id')))
        declare(into, id, kind, declarator)
  }

  // `var` declarations hoist to the function, past blocks but not into nested functions
  const hoistVars = (node: Node, into: Scope) => {
    visit(node, (current) => {
      if (
        current !== node &&
        (functionTypes.has(current.type) || current.type === 'ClassBody')
      )
        return false
      if (current.type === 'VariableDeclaration' && current.kind === 'var')
        variableIds(current, into, 'var')
    })
  }

  const declareBody = (statements: Node[], into: Scope) => {
    for (const statement of statements) {
      const node =
        (statement.type === 'ExportNamedDeclaration' ||
          statement.type === 'ExportDefaultDeclaration') &&
        child(statement, 'declaration')
          ? child(statement, 'declaration')!
          : statement
      switch (node.type) {
        case 'VariableDeclaration':
          if (node.kind !== 'var')
            variableIds(node, into, node.kind === 'const' ? 'const' : 'let')
          break
        case 'FunctionDeclaration': {
          const id = child(node, 'id')
          if (id) declare(into, id, 'function', node)
          break
        }
        case 'ClassDeclaration': {
          const id = child(node, 'id')
          if (id) declare(into, id, 'class', node)
          break
        }
        case 'TSEnumDeclaration':
        case 'TSImportEqualsDeclaration': {
          const id = child(node, 'id')
          if (id) declare(into, id, 'let', node)
          break
        }
        case 'ImportDeclaration':
          if (node.importKind === 'type') break
          for (const specifier of children(node, 'specifiers'))
            if (specifier.importKind !== 'type') {
              const local = child(specifier, 'local')
              if (local) declare(into, local, 'import', specifier)
            }
          break
      }
    }
  }

  const reference = (node: Node, jsx = false) => {
    const name = text(node, 'name')
    if (name === undefined) return
    refs.push({ node, name, scope, binding: resolve(scope, name), jsx })
  }

  const write = (node: Node) => {
    const name = text(node, 'name')
    if (name !== undefined) resolve(scope, name)?.writes.push(node)
  }

  const inScope = (node: Node, kind: ScopeKind, run: () => void) => {
    const next: Scope = { node, kind, parent: scope, bindings: new Map() }
    scopes.set(node, next)
    const previous = scope
    scope = next
    run()
    scope = previous
    return next
  }

  const walkAll = (nodes: Node[]) => {
    for (const node of nodes) walk(node)
  }

  function pattern(node: Node | undefined, assign: boolean) {
    if (!node) return
    switch (node.type) {
      case 'Identifier':
        if (assign) write(node)
        return
      case 'ObjectPattern':
        for (const property of children(node, 'properties')) {
          if (property.type === 'RestElement')
            pattern(child(property, 'argument'), assign)
          else {
            if (property.computed === true) walk(child(property, 'key'))
            pattern(child(property, 'value'), assign)
          }
        }
        return
      case 'ArrayPattern': {
        const elements = node.elements
        if (Array.isArray(elements))
          for (const element of elements) if (isNode(element)) pattern(element, assign)
        return
      }
      case 'RestElement':
        pattern(child(node, 'argument'), assign)
        return
      case 'AssignmentPattern':
        pattern(child(node, 'left'), assign)
        walk(child(node, 'right'))
        return
      case 'TSParameterProperty':
        pattern(child(node, 'parameter'), assign)
        return
      default:
        walk(node)
    }
  }

  function func(node: Node) {
    inScope(node, 'function', () => {
      const params = children(node, 'params')
      for (const param of params)
        for (const id of patternIds(param)) declare(scope, id, 'param')
      const body = child(node, 'body')
      if (body?.type === 'BlockStatement') {
        hoistVars(body, scope)
        declareBody(children(body, 'body'), scope)
      }
      const id = child(node, 'id')
      if (id && node.type === 'FunctionExpression') declare(scope, id, 'local', node)
      for (const param of params) pattern(param, false)
      if (!body) return
      if (body.type === 'BlockStatement') {
        walkAll(children(body, 'body'))
      } else walk(body)
    })
  }

  function walk(node: Node | undefined, parent?: Node): void {
    if (!node) return
    if (isTypeNode(node)) return
    switch (node.type) {
      case 'Identifier':
        reference(node)
        return
      case 'JSXIdentifier': {
        const name = String(node.name)
        if (/^[a-z]/.test(name) && !name.includes('.')) return
        reference(node, true)
        return
      }
      case 'FunctionDeclaration':
      case 'FunctionExpression':
      case 'ArrowFunctionExpression':
        func(node)
        return
      case 'BlockStatement':
      case 'StaticBlock':
        inScope(node, 'block', () => {
          declareBody(children(node, 'body'), scope)
          walkAll(children(node, 'body'))
        })
        return
      case 'ForStatement':
      case 'ForInStatement':
      case 'ForOfStatement':
        inScope(node, 'for', () => {
          for (const key of ['init', 'left']) {
            const head = child(node, key)
            if (head?.type === 'VariableDeclaration' && head.kind !== 'var')
              variableIds(head, scope, head.kind === 'const' ? 'const' : 'let')
          }
          const left = child(node, 'left')
          if (left && left.type !== 'VariableDeclaration') pattern(left, true)
          else walk(left, node)
          walk(child(node, 'init'), node)
          walk(child(node, 'right'), node)
          walk(child(node, 'test'), node)
          walk(child(node, 'update'), node)
          walk(child(node, 'body'), node)
        })
        return
      case 'CatchClause':
        inScope(node, 'catch', () => {
          const param = child(node, 'param')
          for (const id of patternIds(param)) declare(scope, id, 'param')
          pattern(param, false)
          walk(child(node, 'body'), node)
        })
        return
      case 'SwitchStatement': {
        walk(child(node, 'discriminant'), node)
        inScope(node, 'block', () => {
          const cases = children(node, 'cases')
          for (const item of cases) declareBody(children(item, 'consequent'), scope)
          for (const item of cases) {
            walk(child(item, 'test'), item)
            walkAll(children(item, 'consequent'))
          }
        })
        return
      }
      case 'ClassDeclaration':
      case 'ClassExpression':
        walkAll(children(node, 'decorators'))
        walk(child(node, 'superClass'), node)
        inScope(node, 'class', () => {
          const id = child(node, 'id')
          if (id && node.type === 'ClassExpression') declare(scope, id, 'local', node)
          for (const member of children(child(node, 'body') ?? node, 'body')) {
            if (member.computed === true) walk(child(member, 'key'), member)
            walkAll(children(member, 'decorators'))
            if (member.type === 'StaticBlock') walk(member, node)
            else walk(child(member, 'value'), member)
          }
        })
        return
      case 'VariableDeclarator':
        pattern(child(node, 'id'), false)
        walk(child(node, 'init'), node)
        return
      case 'MemberExpression':
        walk(child(node, 'object'), node)
        if (node.computed === true) walk(child(node, 'property'), node)
        return
      case 'Property':
        if (node.computed === true) walk(child(node, 'key'), node)
        walk(child(node, 'value'), node)
        return
      case 'AssignmentExpression': {
        const left = child(node, 'left')
        pattern(left, true)
        walk(child(node, 'right'), node)
        return
      }
      case 'UpdateExpression': {
        const argument = child(node, 'argument')
        if (argument?.type === 'Identifier') write(argument)
        walk(argument, node)
        return
      }
      case 'LabeledStatement':
        walk(child(node, 'body'), node)
        return
      case 'BreakStatement':
      case 'ContinueStatement':
      case 'ImportDeclaration':
      case 'ExportAllDeclaration':
      case 'MetaProperty':
        return
      case 'ExportNamedDeclaration':
        walk(child(node, 'declaration'), node)
        if (!child(node, 'source'))
          for (const specifier of children(node, 'specifiers'))
            walk(child(specifier, 'local'), specifier)
        return
      case 'JSXMemberExpression': {
        let object = child(node, 'object')
        while (object?.type === 'JSXMemberExpression') object = child(object, 'object')
        if (object) reference(object, true)
        return
      }
      case 'JSXAttribute':
        walk(child(node, 'value'), node)
        return
      case 'JSXNamespacedName':
        return
      default:
        if (expressionWrappers.has(node.type)) {
          walk(child(node, 'expression'), node)
          return
        }
        for (const [, next] of childNodes(node)) walk(next, node)
    }
  }

  declareBody(children(program, 'body'), scope)
  hoistVars(program, scope)
  walkAll(children(program, 'body'))

  const scopeAt = (node: Node) => {
    let current: Node | undefined = node
    while (current) {
      const found = scopes.get(current)
      if (found) return found
      current = parents.get(current)
    }
    return scopes.get(program)!
  }

  visit(program, (node, parent) => {
    if (parent) parents.set(node, parent)
  })
  return { program, refs, scopes, parents, resolve, scopeAt }
}

export type Edit = { start: number; end: number; text: string }

// ranges that erase TypeScript-only syntax inside `node`
export function typeErasures(node: Node, source: string, edits: Edit[] = []): Edit[] {
  const remove = (start: number, end: number) => edits.push({ start, end, text: '' })
  const walkNode = (current: Node, parent?: Node): void => {
    const annotation = child(current, 'typeAnnotation')
    switch (current.type) {
      case 'TSTypeAliasDeclaration':
      case 'TSInterfaceDeclaration':
      case 'TSDeclareFunction':
      case 'TSEmptyBodyFunctionExpression':
        remove(current.start, current.end)
        return
      case 'TSEnumDeclaration':
      case 'TSModuleDeclaration':
      case 'TSImportEqualsDeclaration':
      case 'TSParameterProperty':
      case 'TSExportAssignment':
        throw new Error(`unsupported TypeScript syntax in worklet: ${current.type}`)
      case 'TSAsExpression':
      case 'TSSatisfiesExpression':
      case 'TSNonNullExpression':
      case 'TSInstantiationExpression': {
        const expression = child(current, 'expression')!
        // the expression's range leaves out its own parentheses
        let from = expression.end
        while (source[from] === ')' || /\s/.test(source[from]!)) from++
        remove(from, current.end)
        walkNode(expression, current)
        return
      }
      case 'TSTypeAssertion': {
        const expression = child(current, 'expression')!
        const type = child(current, 'typeAnnotation')!
        remove(current.start, source.indexOf('>', type.end) + 1)
        walkNode(expression, current)
        return
      }
    }
    if (current.type === 'Identifier') {
      const name = String(current.name)
      // a `this` parameter is removed with its function below
      if (name === 'this') return
      if (annotation || current.optional === true || parent?.definite === true)
        remove(current.start + name.length, annotation ? annotation.end : current.end)
    } else if (annotation && annotation.type === 'TSTypeAnnotation') {
      remove(annotation.start, annotation.end)
    }
    for (const key of [
      'returnType',
      'typeParameters',
      'typeArguments',
      'superTypeArguments',
    ]) {
      const type = child(current, key)
      if (type) remove(type.start, type.end)
    }
    if (current.type === 'ClassDeclaration' || current.type === 'ClassExpression') {
      const implemented = children(current, 'implements')
      const first = implemented[0]
      const last = implemented.at(-1)
      if (first && last) {
        const keyword = source.lastIndexOf('implements', first.start)
        remove(keyword, last.end)
      }
    }
    if (
      (current.type === 'PropertyDefinition' || current.type === 'MethodDefinition') &&
      (current.declare === true || current.abstract === true)
    ) {
      remove(current.start, current.end)
      return
    }
    if (current.type === 'PropertyDefinition' || current.type === 'MethodDefinition') {
      const key = child(current, 'key')
      if (key) {
        const head = source.slice(current.start, key.start)
        const stripped = head.replace(
          /\b(?:public|private|protected|readonly|override)\s+/g,
          '',
        )
        if (stripped !== head) {
          const first = /\b(?:public|private|protected|readonly|override)\b/.exec(head)!
          const last = [
            ...head.matchAll(/\b(?:public|private|protected|readonly|override)\s+/g),
          ].at(-1)!
          remove(current.start + first.index, current.start + last.index + last[0].length)
        }
      }
    }
    if (
      current.type === 'FunctionExpression' ||
      current.type === 'FunctionDeclaration' ||
      current.type === 'ArrowFunctionExpression'
    ) {
      // a `this` parameter only types the receiver
      const params = children(current, 'params')
      const first = params[0]
      if (first?.type === 'Identifier' && first.name === 'this') {
        const next = params[1]
        remove(first.start, next ? next.start : first.end)
      }
    }
    for (const [, next] of childNodes(current)) {
      if (next.type === 'TSTypeAnnotation' || next.type === 'TSTypeParameterDeclaration')
        continue
      if (isTypeNode(next) && !isStatementType(next)) continue
      walkNode(next, current)
    }
  }
  walkNode(node)
  return edits
}

function isStatementType(node: Node) {
  return (
    node.type === 'TSTypeAliasDeclaration' ||
    node.type === 'TSInterfaceDeclaration' ||
    node.type === 'TSDeclareFunction' ||
    node.type === 'TSEnumDeclaration' ||
    node.type === 'TSModuleDeclaration'
  )
}
