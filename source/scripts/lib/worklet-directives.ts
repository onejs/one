import { basename } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { SourceEdits, editRange } from '../../packages/one-bundler/src/sourceEdits'
import { sourceWords, uniqueName } from './worklet-kernels'
import {
  type Node,
  type Ref,
  type Scope,
  analyze,
  child,
  children,
  functionTypes,
  parseProgram,
  typeErasures,
  visit,
} from './worklet-syntax'

// the classic react-native-worklets transform: a function with a 'worklet'
// directive (or a callback upstream names a worklet) gets its captured values,
// hash and serialized code attached to the function.

const globals = new Set(
  `globalThis Infinity NaN undefined eval isFinite isNaN parseFloat parseInt decodeURI
decodeURIComponent encodeURI encodeURIComponent escape unescape Object Function Boolean Symbol
Error AggregateError EvalError RangeError ReferenceError SyntaxError TypeError URIError
InternalError Number BigInt Math Date String RegExp Array Int8Array Uint8Array Uint8ClampedArray
Int16Array Uint16Array Int32Array Uint32Array BigInt64Array BigUint64Array Float32Array
Float64Array Map Set WeakMap WeakSet ArrayBuffer SharedArrayBuffer DataView Atomics JSON WeakRef
FinalizationRegistry Iterator AsyncIterator Promise GeneratorFunction AsyncGeneratorFunction
Generator AsyncGenerator AsyncFunction Reflect Proxy Intl null this global window self console
performance navigator arguments require fetch Headers Request Response XMLHttpRequest FormData
AbortController AbortSignal Blob FileReader WebSocket queueMicrotask requestAnimationFrame
cancelAnimationFrame setTimeout clearTimeout setImmediate clearImmediate setInterval
clearInterval HermesInternal _WORKLET`.split(/\s+/),
)

const gestureObjects = new Set(
  'Tap Pan Pinch Rotation Fling LongPress ForceTouch Native Manual Race Simultaneous Exclusive Hover'.split(
    ' ',
  ),
)
const gestureBuilderMethods = new Set(
  'onBegin onStart onEnd onFinalize onUpdate onChange onTouchesDown onTouchesMove onTouchesUp onTouchesCancelled'.split(
    ' ',
  ),
)
const gestureObjectHooks = new Set(
  'useTapGesture usePanGesture usePinchGesture useRotationGesture useFlingGesture useLongPressGesture useNativeGesture useManualGesture useHoverGesture'.split(
    ' ',
  ),
)

const layoutAnimations = new Set(
  `BounceIn BounceInDown BounceInLeft BounceInRight BounceInUp BounceOut BounceOutDown BounceOutLeft
BounceOutRight BounceOutUp FadeIn FadeInDown FadeInLeft FadeInRight FadeInUp FadeOut FadeOutDown
FadeOutLeft FadeOutRight FadeOutUp FlipInEasyX FlipInEasyY FlipInXDown FlipInXUp FlipInYLeft
FlipInYRight FlipOutEasyX FlipOutEasyY FlipOutXDown FlipOutXUp FlipOutYLeft FlipOutYRight
LightSpeedInLeft LightSpeedInRight LightSpeedOutLeft LightSpeedOutRight PinwheelIn PinwheelOut
RollInLeft RollInRight RollOutLeft RollOutRight RotateInDownLeft RotateInDownRight RotateInUpLeft
RotateInUpRight RotateOutDownLeft RotateOutDownRight RotateOutUpLeft RotateOutUpRight SlideInDown
SlideInLeft SlideInRight SlideInUp SlideOutDown SlideOutLeft SlideOutRight SlideOutUp StretchInX
StretchInY StretchOutX StretchOutY ZoomIn ZoomInDown ZoomInEasyDown ZoomInEasyUp ZoomInLeft
ZoomInRight ZoomInRotate ZoomInUp ZoomOut ZoomOutDown ZoomOutEasyDown ZoomOutEasyUp ZoomOutLeft
ZoomOutRight ZoomOutRotate ZoomOutUp Layout LinearTransition SequencedTransition FadingTransition
JumpingTransition CurvedTransition EntryExitTransition`.split(/\s+/),
)
const layoutChainMethods = new Set(
  `build duration delay getDuration randomDelay getDelay getDelayFunction easing rotate springify
damping mass stiffness overshootClamping energyThreshold restDisplacementThreshold
restSpeedThreshold withInitialValues getAnimationAndConfig easingX easingY easingWidth
easingHeight entering exiting reverse`.split(/\s+/),
)

const objectHooks = new Set(['useAnimatedScrollHandler', ...gestureObjectHooks])
const functionHooks = new Set(
  `useFrameCallback useAnimatedStyle useAnimatedProps createAnimatedPropAdapter useDerivedValue
useAnimatedScrollHandler useAnimatedReaction withTiming withSpring withDecay withRepeat runOnUI
executeOnUIRuntimeSync scheduleOnUI runOnUISync runOnUIAsync runOnRuntime runOnRuntimeSync
runOnRuntimeAsync scheduleOnRuntime runOnRuntimeSyncWithId scheduleOnRuntimeWithId`.split(
    /\s+/,
  ),
)
const argumentIndices = new Map<string, number[]>([
  ['useFrameCallback', [0]],
  ['useAnimatedStyle', [0]],
  ['useAnimatedProps', [0]],
  ['createAnimatedPropAdapter', [0]],
  ['useDerivedValue', [0]],
  ['useAnimatedScrollHandler', [0]],
  ['useAnimatedReaction', [0, 1]],
  ['withTiming', [2, 3]],
  ['withSpring', [2, 3]],
  ['withDecay', [1]],
  ['withRepeat', [3]],
  ['runOnUI', [0]],
  ['executeOnUIRuntimeSync', [0]],
  ['scheduleOnUI', [0]],
  ['runOnUISync', [0]],
  ['runOnUIAsync', [0]],
  ['runOnRuntime', [1]],
  ['runOnRuntimeSync', [1]],
  ['runOnRuntimeAsync', [1]],
  ['scheduleOnRuntime', [1]],
  ['runOnRuntimeSyncWithId', [1]],
  ['scheduleOnRuntimeWithId', [1]],
  ...[...gestureObjectHooks, ...gestureBuilderMethods].map((name): [string, number[]] => [
    name,
    [0],
  ]),
])

function isRelease() {
  const env = process.env.BABEL_ENV ?? process.env.NODE_ENV ?? 'development'
  if (/(prod|release|stag[ei])/i.test(env)) return true
  if (/dev/i.test(env)) return false
  return false
}

function toIdentifier(input: string) {
  let name = input
    .replace(/[^a-zA-Z0-9$_]/g, '-')
    .replace(/^[-0-9]+/, '')
    .replace(/[-\s]+(.)?/g, (_, character: string | undefined) =>
      character ? character.toUpperCase() : '',
    )
  if (!/^[A-Za-z_$][\w$]*$/.test(name)) name = `_${name}`
  return name || '_'
}

function workletHash(code: string) {
  let index = code.length
  let first = 5381
  let second = 52711
  while (index--) {
    const character = code.charCodeAt(index)
    first = (first * 33) ^ character
    second = (second * 33) ^ character
  }
  return (first >>> 0) * 4096 + (second >>> 0)
}

const minifier = new Bun.Transpiler({
  loader: 'js',
  minifyWhitespace: true,
  deadCodeElimination: false,
})

function directives(fn: Node) {
  const body = child(fn, 'body')
  return body?.type === 'BlockStatement'
    ? children(body, 'body').filter(
        (statement) => typeof statement.directive === 'string',
      )
    : []
}

function hasDirective(fn: Node, value: string) {
  return directives(fn).some((statement) => statement.directive === value)
}

type Done = { owner: Node; replacement: string; free: string[] }

export function transformWorkletDirectives(source: string, path: string) {
  const location = posixSeparators(path)
  const program = parseProgram(source, path)
  const analysis = analyze(program)
  const { parents } = analysis
  const edits = new SourceEdits(source)
  const taken = sourceWords(source)
  const release = isRelease()
  const refAt = new Map<Node, Ref>(analysis.refs.map((ref) => [ref.node, ref]))
  const marked = new Set<Node>()
  const named = new Map<Node, { name: string; binding: Ref['binding'] }>()
  let touched = false

  const isFunction = (node: Node) => functionTypes.has(node.type)
  const ownerOf = (fn: Node) => {
    const parent = parents.get(fn)
    if (
      parent?.type === 'Property' &&
      (parent.method === true || parent.kind === 'get' || parent.kind === 'set') &&
      child(parent, 'value') === fn
    )
      return parent
    if (parent?.type === 'MethodDefinition' && parent.kind === 'method') return parent
    return fn
  }

  const functions: Node[] = []
  visit(program, (node) => {
    if (isFunction(node)) functions.push(node)
  })

  visit(program, (node) => {
    if (
      node.type === 'ClassDeclaration' &&
      children(child(node, 'body') ?? node, 'body').some(
        (member) =>
          member.type === 'PropertyDefinition' &&
          child(member, 'key')?.name === '__workletClass',
      )
    )
      throw new Error('[Worklets] worklet classes are not supported in native builds')
  })

  // overload signatures disappear before a worklet can replace the implementation
  for (const statement of children(program, 'body')) {
    const declaration =
      statement.type === 'ExportNamedDeclaration'
        ? child(statement, 'declaration')
        : statement
    if (declaration?.type === 'TSDeclareFunction') {
      editRange(edits, statement.start, statement.end, '')
      touched = true
    }
  }

  // a const arrow worklet that calls itself is named so the plugin binds recursion
  for (const fn of functions) {
    const declarator = parents.get(fn)
    const id = declarator && child(declarator, 'id')
    const declaration = declarator && parents.get(declarator)
    const body = child(fn, 'body')
    if (
      fn.type !== 'ArrowFunctionExpression' ||
      declarator?.type !== 'VariableDeclarator' ||
      declaration?.kind !== 'const' ||
      id?.type !== 'Identifier' ||
      body?.type !== 'BlockStatement' ||
      !hasDirective(fn, 'worklet')
    )
      continue
    const binding =
      refAt.get(id)?.binding ??
      analysis.resolve(analysis.scopeAt(declarator), String(id.name))
    if (
      analysis.refs.some(
        (ref) =>
          ref.binding === binding && ref.node.start >= fn.start && ref.node.end <= fn.end,
      )
    )
      named.set(fn, { name: String(id.name), binding })
  }

  const workletizable = (node: Node) => isFunction(node)
  const asObject = (node: Node) => node.type === 'ObjectExpression'

  // upstream resolves identifiers argument to the function or object they name
  function findReferenced(
    identifier: Node,
    acceptFunction: boolean,
    acceptObject: boolean,
  ): Node | undefined {
    const ref = refAt.get(identifier)
    const binding = ref?.binding
    if (!binding) return
    if (acceptFunction && binding.declaration?.type === 'FunctionDeclaration')
      return binding.declaration
    const accept = (node: Node | undefined): Node | undefined => {
      if (!node) return
      if (acceptFunction && workletizable(node)) return node
      if (acceptObject && asObject(node)) return node
      if (node.type === 'Identifier' && refAt.has(node))
        return findReferenced(node, acceptFunction, acceptObject)
    }
    if (binding.writes.length === 0) {
      if (binding.declaration?.type !== 'VariableDeclarator') return
      return accept(child(binding.declaration, 'init'))
    }
    for (const write of [...binding.writes].reverse()) {
      const target =
        write.type === 'AssignmentExpression' ? child(write, 'right') : undefined
      if (!target) continue
      if (
        (acceptFunction && workletizable(target)) ||
        (acceptObject && asObject(target)) ||
        target.type === 'Identifier'
      )
        return accept(target)
    }
  }

  function addDirectives(fn: Node) {
    const body = child(fn, 'body')
    if (body?.type !== 'BlockStatement' && fn.type !== 'ArrowFunctionExpression') return
    marked.add(fn)
  }

  function forEachWorkletizable(
    node: Node,
    acceptFunction: boolean,
    acceptObject: boolean,
    callback: (fn: Node) => void,
  ) {
    let found: Node | undefined
    if (acceptFunction && workletizable(node)) found = node
    else if (acceptObject && asObject(node)) found = node
    else if (node.type === 'Identifier')
      found = findReferenced(node, acceptFunction, acceptObject)
    if (!found) return
    if (workletizable(found)) callback(found)
    else
      for (const property of children(found, 'properties')) {
        const value = child(property, 'value')
        if (property.type !== 'Property' || !value)
          throw new Error(
            `[Worklets] '${property.type}' as to-be workletized argument is not supported for object hooks.`,
          )
        if (property.method === true) callback(value)
        else forEachWorkletizable(value, true, false, callback)
      }
  }

  function gestureObject(node: Node | undefined): boolean {
    const callee = node?.type === 'CallExpression' ? child(node, 'callee') : undefined
    const owner = callee && child(callee, 'object')
    const property = callee && child(callee, 'property')
    return (
      callee?.type === 'MemberExpression' &&
      owner?.type === 'Identifier' &&
      owner.name === 'Gesture' &&
      property?.type === 'Identifier' &&
      gestureObjects.has(String(property.name))
    )
  }

  function containsGestureObject(node: Node | undefined): boolean {
    if (gestureObject(node)) return true
    const callee = node?.type === 'CallExpression' ? child(node, 'callee') : undefined
    return (
      callee?.type === 'MemberExpression' &&
      containsGestureObject(child(callee, 'object'))
    )
  }

  function gestureCallback(callee: Node | undefined) {
    const property = callee && child(callee, 'property')
    return (
      callee?.type === 'MemberExpression' &&
      property?.type === 'Identifier' &&
      gestureBuilderMethods.has(String(property.name)) &&
      containsGestureObject(child(callee, 'object'))
    )
  }

  function layoutChain(node: Node | undefined): boolean {
    if (!node) return false
    if (node.type === 'Identifier') return layoutAnimations.has(String(node.name))
    if (node.type === 'NewExpression') {
      const callee = child(node, 'callee')
      return callee?.type === 'Identifier' && layoutAnimations.has(String(callee.name))
    }
    if (node.type === 'CallExpression') {
      const callee = child(node, 'callee')
      const property = callee && child(callee, 'property')
      return (
        callee?.type === 'MemberExpression' &&
        property?.type === 'Identifier' &&
        layoutChainMethods.has(String(property.name)) &&
        layoutChain(child(callee, 'object'))
      )
    }
    return false
  }

  function layoutCallback(callee: Node | undefined) {
    const property = callee && child(callee, 'property')
    return (
      callee?.type === 'MemberExpression' &&
      property?.type === 'Identifier' &&
      property.name === 'withCallback' &&
      layoutChain(child(callee, 'object'))
    )
  }

  visit(program, (node, parent) => {
    if (isFunction(node) && parent?.type === 'CallExpression') {
      const callee = child(parent, 'callee')
      if (gestureCallback(callee) || layoutCallback(callee)) addDirectives(node)
    }
    if (node.type !== 'CallExpression') return
    let callee = child(node, 'callee')
    if (callee?.type === 'SequenceExpression')
      callee = children(callee, 'expressions').at(-1)
    if (!callee) return
    const property = child(callee, 'property')
    const name =
      callee.type === 'Identifier'
        ? String(callee.name)
        : callee.type === 'MemberExpression' && property?.type === 'Identifier'
          ? String(property.name)
          : undefined
    if (name === undefined) return
    const args = children(node, 'arguments')
    if (functionHooks.has(name) || objectHooks.has(name)) {
      const indices = argumentIndices.get(name)!
      for (const [index, arg] of args.entries())
        if (indices.includes(index))
          forEachWorkletizable(
            arg,
            functionHooks.has(name),
            objectHooks.has(name),
            addDirectives,
          )
    } else if (gestureCallback(callee)) {
      for (const arg of args) forEachWorkletizable(arg, true, true, addDirectives)
    }
  })

  // a file-level 'worklet' directive workletizes every top-level function and object member
  const prologue = children(program, 'body').find(
    (statement) => statement.directive === 'worklet',
  )
  if (prologue) {
    editRange(edits, prologue.start, prologue.end, '')
    touched = true
    const entity = (node: Node | undefined) => {
      if (!node) return
      if (isFunction(node)) addDirectives(node)
      else if (node.type === 'ObjectExpression')
        for (const property of children(node, 'properties')) {
          const value = child(property, 'value')
          if (property.type === 'Property' && property.method === true && value)
            addDirectives(value)
          else if (property.type === 'Property') entity(value)
        }
      else if (node.type === 'VariableDeclaration')
        for (const declarator of children(node, 'declarations'))
          entity(child(declarator, 'init'))
      else if (node.type === 'ClassDeclaration')
        throw new Error('[Worklets] worklet classes are not supported in native builds')
    }
    for (const statement of children(program, 'body'))
      entity(
        statement.type === 'ExportNamedDeclaration' ||
          statement.type === 'ExportDefaultDeclaration'
          ? child(statement, 'declaration')
          : statement,
      )
    // commonjs exports must follow worklet initialization
    const exported = (statement: Node) => {
      const expression = child(statement, 'expression')
      const left =
        expression?.type === 'AssignmentExpression' && child(expression, 'left')
      let target = left && left.type === 'MemberExpression' ? left : undefined
      while (target && child(target, 'object')?.type === 'MemberExpression')
        target = child(target, 'object')
      const object = target && child(target, 'object')
      const property = target && child(target, 'property')
      return (
        statement.type === 'ExpressionStatement' &&
        object?.type === 'Identifier' &&
        (object.name === 'exports' ||
          (object.name === 'module' &&
            property?.type === 'Identifier' &&
            property.name === 'exports'))
      )
    }
    for (const statement of children(program, 'body'))
      if (exported(statement)) {
        editRange(edits, statement.start, statement.end, '')
        edits.appendLeft(
          source.length,
          `\n${source.slice(statement.start, statement.end)}`,
        )
      }
  }

  const isWorklet = (fn: Node) => {
    const body = child(fn, 'body')
    if (!body) return false
    if (marked.has(fn)) return true
    return body.type === 'BlockStatement' && hasDirective(fn, 'worklet')
  }
  const worklets = functions.filter(isWorklet)

  const ancestorWorklet = (fn: Node) => {
    for (let current = parents.get(fn); current; current = parents.get(current))
      if (worklets.includes(current)) return current
  }

  const nested = new Map<Node, Node[]>()
  for (const fn of worklets) {
    const outer = ancestorWorklet(fn)
    if (outer) nested.set(outer, [...(nested.get(outer) ?? []), fn])
  }

  let number = 1
  const workletNames = (fn: Node) => {
    const parts = location.split('/')
    const library = parts.indexOf('node_modules')
    const origin =
      library === -1 ? basename(path) : `${parts[library + 1]}_${basename(path)}`
    const suffix = `${origin}${number++}`
    const owner = ownerOf(fn)
    const key = owner !== fn ? child(owner, 'key') : undefined
    const id = child(fn, 'id')
    const own =
      named.get(fn)?.name ??
      (owner !== fn && key?.type === 'Identifier' && owner.computed !== true
        ? String(key.name)
        : owner === fn &&
            (fn.type === 'FunctionDeclaration' || fn.type === 'FunctionExpression') &&
            id
          ? String(id.name)
          : '')
    return {
      workletName: own ? toIdentifier(`${own}_${suffix}`) : toIdentifier(suffix),
      reactName: own || toIdentifier(suffix),
    }
  }

  const topLevel = (node: Node) => {
    let current = node
    while (parents.get(current) !== program) current = parents.get(current)!
    return current
  }

  // init data a function pulls into its own body (limit-init-data-hoisting) travels with that body
  const hoisted: { at: number; text: string }[] = []
  const hoistedNames = new Set<string>()
  const declares = new Set([
    'Program',
    'BlockStatement',
    'StaticBlock',
    'ExportNamedDeclaration',
    'ExportDefaultDeclaration',
  ])

  function lower(fn: Node): Done {
    const inner = (nested.get(fn) ?? []).map(lower)
    const inInner = (start: number, end: number) =>
      inner.some(({ owner }) => start >= owner.start && end <= owner.end)

    const owner = ownerOf(fn)
    const body = child(fn, 'body')!
    const block = body.type === 'BlockStatement'
    const params = children(fn, 'params').filter(
      (param) => !(param.type === 'Identifier' && param.name === 'this'),
    )
    const expressionStart = block ? body.start : source.lastIndexOf('=>', body.start) + 2
    const regions = [
      ...(params.length ? [[params[0]!.start, params.at(-1)!.end] as const] : []),
      [expressionStart, fn.end] as const,
    ]
    const erasures = typeErasures(fn, source).filter(
      ({ start, end }) =>
        !inInner(start, end) && regions.some(([from, to]) => start >= from && end <= to),
    )

    // closure: references that live outside the function, in source order
    const selfBinding = named.get(fn)?.binding
    const own = child(fn, 'id')
    const isSelf = (binding: Ref['binding']) =>
      !!binding &&
      ((own && binding.id === own) || (selfBinding && binding === selfBinding))
    const events: { name: string; at: number; binding: Ref['binding']; jsx: boolean }[] =
      []
    const selfRefs: Ref[] = []
    for (const ref of analysis.refs) {
      if (
        ref.node.start < fn.start ||
        ref.node.end > fn.end ||
        inInner(ref.node.start, ref.node.end)
      )
        continue
      if (isSelf(ref.binding)) selfRefs.push(ref)
      else
        events.push({
          name: ref.name,
          at: ref.node.start,
          binding: ref.binding,
          jsx: ref.jsx,
        })
    }
    for (const result of inner) {
      const scope = analysis.scopeAt(result.owner)
      const outside =
        scope.node === result.owner || ownerOf(scope.node) === result.owner
          ? scope.parent!
          : scope
      for (const name of result.free)
        events.push({
          name,
          at: result.owner.start,
          binding: analysis.resolve(outside, name),
          jsx: false,
        })
    }
    events.sort((a, b) => a.at - b.at)
    const closure: string[] = []
    const withClosure = !hasDirective(fn, 'no-worklet-closure')
    const seen = new Set<string>()
    for (const { name, binding, jsx } of events) {
      if (!withClosure || jsx || seen.has(name) || hoistedNames.has(name)) continue
      if (!binding) {
        if (globals.has(name)) continue
      } else if (binding.scope.node.start >= fn.start && binding.scope.node.end <= fn.end)
        continue
      seen.add(name)
      closure.push(name)
    }

    const { workletName, reactName } = workletNames(fn)
    const parent = parents.get(owner)
    const declared =
      fn.type === 'FunctionDeclaration' && own && parent && declares.has(parent.type)
    const generator = fn.generator === true ? '*' : ''
    const prefix = fn.async === true ? 'async ' : ''
    const keepsMemo = directives(fn).some(
      (statement) => statement.directive === 'use no memo',
    )

    const build = (code: boolean) => {
      const e = new SourceEdits(source)
      const head = `${code ? '(' : ''}${prefix}function${generator} ${code ? workletName : declared ? reactName : ''}(`
      const decl = [
        ...(code && selfRefs.length ? [`const ${workletName} = this._recur;`] : []),
        ...(code && closure.length
          ? [`const [${closure.join(', ')}] = this.__closure;`]
          : []),
      ].join('')
      const memo = code || keepsMemo ? '' : "'use no memo';"
      const start = params.length ? params[0]!.start : expressionStart
      editRange(e, 0, start, params.length ? `${head}` : `${head}) `)
      if (params.length) editRange(e, params.at(-1)!.end, expressionStart, ') ')
      if (block) {
        const last = directives(fn).at(-1)
        const anchor = code || !last ? body.start + 1 : last.end
        e.appendLeft(anchor, code ? decl : memo)
        if (code) {
          for (const statement of directives(fn))
            editRange(e, statement.start, statement.end, '')
        } else
          for (const statement of directives(fn))
            if (
              statement.directive === 'worklet' ||
              statement.directive === 'no-worklet-closure' ||
              statement.directive === 'limit-init-data-hoisting'
            )
              editRange(e, statement.start, statement.end, '')
        editRange(e, body.end, source.length, code ? ')' : '')
      } else {
        e.appendLeft(expressionStart, `{${decl}${memo}return `)
        e.appendLeft(fn.end, ';}')
        editRange(e, fn.end, source.length, code ? ')' : '')
      }
      for (const { start, end, text } of erasures) editRange(e, start, end, text)
      for (const { at, text } of hoisted)
        if (at >= fn.start && at <= fn.end && !inInner(at, at)) e.appendLeft(at, text)
      for (const result of inner)
        editRange(e, result.owner.start, result.owner.end, result.replacement)
      if (code) {
        visit(body, (node) => {
          if (inInner(node.start, node.end)) return false
          if (
            node.type === 'ExpressionStatement' &&
            typeof node.directive === 'string' &&
            !directives(fn).includes(node)
          )
            editRange(e, node.start, node.end, '')
        })
        for (const ref of selfRefs) {
          const parent = parents.get(ref.node)
          editRange(
            e,
            ref.node.start,
            ref.node.end,
            parent?.type === 'Property' && parent.shorthand === true
              ? `${ref.name}: ${workletName}`
              : workletName,
          )
        }
      }
      return e
    }

    const codeEdits = build(true)
    let code = codeEdits.toString()
    let hasJSX = false
    visit(fn, (node) => {
      if (node.type.startsWith('JSX')) hasJSX = true
    })
    if (release && !hasJSX) code = minifier.transformSync(code).trim().replace(/;$/, '')
    const hash = workletHash(code)
    const initName = uniqueName(`worklet_${hash}_init_data`, taken)
    const initProperties = [`code: ${JSON.stringify(code)}`]
    if (!release) initProperties.push(`location: ${JSON.stringify(location)}`)
    if (!release) {
      const map = JSON.parse(
        codeEdits.generateMap({ source: path, hires: 'boundary' }).toString(),
      )
      initProperties.push(`sourceMap: ${JSON.stringify(JSON.stringify(map))}`)
    }
    const statement = topLevel(owner)
    const hoistTarget = hasDirective(fn, 'limit-init-data-hoisting')
      ? (() => {
          for (let current = parents.get(fn); current; current = parents.get(current))
            if (isFunction(current)) return child(current, 'body')
        })()
      : undefined
    const declaration = `const ${initName} = { ${initProperties.join(', ')} };\n`
    if (hoistTarget?.type === 'BlockStatement') {
      const last = children(hoistTarget, 'body').find(
        (item) => typeof item.directive !== 'string',
      )
      const at = last ? last.start : hoistTarget.end - 1
      if (ancestorWorklet(fn)) {
        hoisted.push({ at, text: declaration })
        hoistedNames.add(initName)
      } else edits.appendLeft(at, declaration)
    } else edits.appendLeft(statement.start, declaration)

    const lineOffset = closure.length > 0 ? 1 - (closure.length + 2) : 1
    const metadata = [
      ...(closure.length ? [`${reactName}.__closure = [${closure.join(', ')}];`] : []),
      `${reactName}.__workletHash = ${hash};`,
      `${reactName}.__initData = ${initName};`,
      ...(release
        ? []
        : [`${reactName}.__stackDetails = [new global.Error(), ${lineOffset}, -27];`]),
    ]
    const free = [initName, ...closure]
    const implementation = build(false).toString()
    // another worklet in this scope can capture the function before its declaration
    if (declared)
      return { owner, replacement: [implementation, ...metadata].join('\n'), free }
    const lines = [
      `const ${reactName} = ${implementation};`,
      ...metadata,
      `return ${reactName};`,
    ]
    const call = `(function ${workletName}Factory([${free.join(', ')}]) {\n${lines.join('\n')}\n})([${free.join(', ')}])`

    let replacement = call
    const key = owner !== fn ? child(owner, 'key') : undefined
    const keyText = key
      ? owner.computed === true
        ? `[${source.slice(key.start, key.end)}]`
        : source.slice(key.start, key.end)
      : ''
    if (owner.type === 'Property') replacement = `${keyText}: ${call}`
    else if (owner.type === 'MethodDefinition')
      replacement = `${owner.static === true ? 'static ' : ''}${keyText} = ${call};`
    return { owner, replacement, free }
  }

  for (const fn of worklets)
    if (!ancestorWorklet(fn)) {
      const result = lower(fn)
      editRange(edits, result.owner.start, result.owner.end, result.replacement)
      touched = true
    }
  if (!touched) return
  return {
    contents: edits.toString(),
    map: edits.generateMap({ source: path, hires: 'boundary' }).toString(),
  }
}
