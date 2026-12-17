import { SourceEdits, editRange } from '../../packages/one-bundler/src/sourceEdits'
import { compileWorkletKernel } from '../../packages/peachsim/src/worklet-kernel'
import {
  type Analysis,
  type Node,
  type Ref,
  analyze,
  child,
  children,
  parseProgram,
  typeErasures,
  visit,
} from './worklet-syntax'

const hooks = new Set(['useAnimatedStyle', 'useDerivedValue', 'useAnimatedReaction'])

// a static `a.b.c` chain, as the names it reads
function staticMember(node: Node | undefined): string[] | undefined {
  if (node?.type === 'Identifier') return [String(node.name)]
  if (
    node?.type === 'MemberExpression' &&
    node.computed !== true &&
    child(node, 'property')?.type === 'Identifier'
  ) {
    const object = staticMember(child(node, 'object'))
    return object && [...object, String(child(node, 'property')!.name)]
  }
}

// the first reference of each name that lives outside `fn`, in source order
export function capturedNames(analysis: Analysis, fn: Node) {
  const captured = new Map<string, Ref>()
  for (const ref of analysis.refs) {
    if (ref.node.start < fn.start || ref.node.end > fn.end || captured.has(ref.name))
      continue
    const scope = ref.binding?.scope
    if (!scope || (scope.node.start >= fn.start && scope.node.end <= fn.end)) continue
    captured.set(ref.name, ref)
  }
  return captured
}

export function uniqueName(base: string, taken: Set<string>) {
  for (let index = 1; ; index++) {
    const name = `_${base}${index > 1 ? index : ''}`
    if (!taken.has(name)) {
      taken.add(name)
      return name
    }
  }
}

export function sourceWords(source: string) {
  return new Set(source.match(/[\p{ID_Continue}$]+/gu))
}

// retain the original function; only arithmetic recipes cross into the core.
export function transformReanimatedSource(source: string, path: string) {
  if (!/useAnimatedStyle|useDerivedValue|useAnimatedReaction/.test(source)) return
  const program = parseProgram(source, path)
  const analysis = analyze(program)
  const edits = new SourceEdits(source)
  const taken = sourceWords(source)
  let changed = false

  visit(program, (call) => {
    if (call.type !== 'CallExpression') return
    const callee = child(call, 'callee')
    const hook = callee?.type === 'Identifier' ? String(callee.name) : undefined
    if (!hook || !hooks.has(hook)) return
    const fn = children(call, 'arguments')[0]
    if (
      !fn ||
      (fn.type !== 'ArrowFunctionExpression' && fn.type !== 'FunctionExpression')
    )
      return

    const closure = new Map<string, string>()
    for (const name of capturedNames(analysis, fn).keys()) closure.set(name, name)
    const originalClosure = new Map(closure)
    const names = [...closure.keys()]

    const body = child(fn, 'body')!
    const block = body.type === 'BlockStatement'
    // an expression body keeps its own parentheses: its range stops inside them
    const region = block
      ? body
      : { start: source.lastIndexOf('=>', body.start) + 2, end: fn.end }
    const kernel = new SourceEdits(source)
    for (const erasure of typeErasures(fn, source))
      if (erasure.start >= region.start && erasure.end <= region.end)
        editRange(kernel, erasure.start, erasure.end, erasure.text)

    const shared = new Map<string, string>()
    visit(body, (node) => {
      if (node.type !== 'CallExpression' || children(node, 'arguments').length > 0) return
      const member = child(node, 'callee')
      const object = member && child(member, 'object')
      if (
        member?.type !== 'MemberExpression' ||
        member.computed === true ||
        child(member, 'property')?.type !== 'Identifier' ||
        child(member, 'property')!.name !== 'get' ||
        object?.type !== 'MemberExpression'
      )
        return
      const chain = staticMember(object)
      if (!chain) return
      const key = chain.join('.')
      let uid = shared.get(key)
      if (!uid) {
        uid = uniqueName('shared', taken)
        shared.set(key, uid)
        names.push(uid)
        closure.set(uid, chain.join('?.'))
      }
      editRange(kernel, object.start, object.end, uid)
    })

    if (hook === 'useDerivedValue') {
      const statements = block ? children(body, 'body') : []
      for (const statement of statements) {
        const argument = child(statement, 'argument')
        if (statement.type === 'ReturnStatement' && argument) {
          kernel.appendLeft(argument.start, '{value:')
          kernel.appendLeft(argument.end, '}')
        }
      }
    }
    if (!block && hook === 'useDerivedValue') {
      kernel.appendLeft(region.start, '{value:')
      kernel.appendLeft(region.end, '}')
    }

    const declaration = `const [${names.join(',')}] = this.__closure;`
    const rewritten = kernel.toString()
    const edited = rewritten.slice(
      region.start,
      rewritten.length - (source.length - region.end),
    )
    const bodyText = block ? edited.slice(1, -1) : `return ${edited.trim()};`
    const kernelSource = `${fn.async === true ? 'async ' : ''}function ${fn.generator === true ? '*' : ''}() {${declaration}${bodyText}}`
    const recipe = compileWorkletKernel(kernelSource, (code) => ({
      body: parseProgram(code, 'kernel.js').body,
    }))

    const entries = [...(recipe ? closure : originalClosure).values()]
    edits.appendLeft(fn.start, 'Object.assign(')
    edits.appendLeft(
      fn.end,
      `, {${recipe ? `__peachKernel: ${JSON.stringify(recipe)}, ` : ''}__closure: [${entries.join(', ')}]})`,
    )
    changed = true
    return false
  })
  if (!changed) return
  return {
    contents: edits.toString(),
    map: edits.generateMap({ source: path, hires: 'boundary' }).toString(),
  }
}
