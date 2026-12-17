import type {
  WorkletKernelSide,
  WorkletKernelStep,
  WorkletKernelOp,
  WorkletKernel,
} from '@one/runtime/kernel/worklet-kernel'

interface Node {
  type: string
  [key: string]: unknown
}

class Unsupported extends Error {}

function isNode(value: unknown): value is Node {
  return (
    value !== null &&
    typeof value === 'object' &&
    typeof Reflect.get(value, 'type') === 'string'
  )
}

function node(value: unknown): Node {
  if (!isNode(value)) throw new Unsupported()
  return value
}

function nodes(value: unknown): Node[] {
  if (!Array.isArray(value)) throw new Unsupported()
  return value.map(node)
}

function name(value: unknown): string {
  const n = node(value)
  if (n.type !== 'Identifier' || typeof n.name !== 'string') throw new Unsupported()
  return n.name
}

// the static key a non-computed member or property names
function key(owner: Node, value: unknown): string {
  if (owner.computed === true) throw new Unsupported()
  const n = node(value)
  if (n.type === 'Identifier' && typeof n.name === 'string') return n.name
  if (n.type === 'Literal' && typeof n.value === 'string') return n.value
  throw new Unsupported()
}

const MATH: Record<string, { op: WorkletKernelOp; arity: number | 'any' }> = {
  min: { op: 'min', arity: 'any' },
  max: { op: 'max', arity: 'any' },
  abs: { op: 'abs', arity: 1 },
  sqrt: { op: 'sqrt', arity: 1 },
  exp: { op: 'exp', arity: 1 },
  sin: { op: 'sin', arity: 1 },
  cos: { op: 'cos', arity: 1 },
  pow: { op: 'pow', arity: 2 },
}

const BINARY: Record<string, WorkletKernelOp> = {
  '+': 'add',
  '-': 'sub',
  '*': 'mul',
  '/': 'quotient',
  '**': 'pow',
}

class Recipe {
  readonly steps: WorkletKernelStep[] = []
  readonly #interned = new Map<string, number>()
  readonly locals = new Map<string, number>()
  readonly written = new Map<number, number>()

  constructor(
    readonly closure: Map<string, number>,
    readonly event: string | undefined,
  ) {}

  step(step: WorkletKernelStep): number {
    const id = JSON.stringify(step)
    const held = this.#interned.get(id)
    if (held !== undefined) return held
    this.steps.push(step)
    this.#interned.set(id, this.steps.length - 1)
    return this.steps.length - 1
  }

  // a read of the shared value `identifier` names: what an earlier statement assigned it, else
  // the value it held when the worklet began
  shared(identifier: unknown): number {
    const slot = this.slot(identifier)
    return this.written.get(slot) ?? this.step(['shared', slot])
  }

  slot(identifier: unknown): number {
    const slot = this.closure.get(name(identifier))
    if (slot === undefined) throw new Unsupported()
    return slot
  }

  // a comparison as a kernel 1 or 0, for a conditional's test
  test(expression: Node): number {
    if (expression.type !== 'BinaryExpression') throw new Unsupported()
    const left = this.value(node(expression.left))
    const right = this.value(node(expression.right))
    switch (expression.operator) {
      case '>':
        return this.step(['op', 'gt', left, right])
      case '>=':
        return this.step(['op', 'gte', left, right])
      case '<':
        return this.step(['op', 'gt', right, left])
      case '<=':
        return this.step(['op', 'gte', right, left])
    }
    throw new Unsupported()
  }

  side(expression: Node): WorkletKernelSide {
    if (expression.type === 'Literal' && typeof expression.value === 'string')
      return expression.value
    if (expression.type === 'MemberExpression')
      return [
        'member',
        this.slot(expression.object),
        key(expression, expression.property),
      ]
    throw new Unsupported()
  }

  extrapolation(argument: unknown): readonly [WorkletKernelSide, WorkletKernelSide] {
    if (argument === undefined) return [null, null]
    const expression = node(argument)
    if (expression.type !== 'ObjectExpression') {
      const side = this.side(expression)
      return [side, side]
    }
    let left: WorkletKernelSide = null
    let right: WorkletKernelSide = null
    for (const property of nodes(expression.properties)) {
      if (
        property.type !== 'Property' ||
        property.kind !== 'init' ||
        property.method === true
      )
        throw new Unsupported()
      const which = key(property, property.key)
      if (which === 'extrapolateLeft') left = this.side(node(property.value))
      else if (which === 'extrapolateRight') right = this.side(node(property.value))
      else throw new Unsupported()
    }
    return [left, right]
  }

  list(argument: unknown): number[] {
    const array = node(argument)
    if (array.type !== 'ArrayExpression') throw new Unsupported()
    return nodes(array.elements).map((element) => this.value(element))
  }

  value(expression: Node): number {
    switch (expression.type) {
      case 'Literal':
        if (typeof expression.value !== 'number') throw new Unsupported()
        return this.step(['number', expression.value])
      case 'Identifier': {
        const local = this.locals.get(name(expression))
        if (local !== undefined) return local
        if (name(expression) === this.event) return this.step(['event', ''])
        return this.step(['closure', this.slot(expression)])
      }
      case 'MemberExpression': {
        const object = node(expression.object)
        const field = key(expression, expression.property)
        if (field === 'value' && object.type === 'Identifier') return this.shared(object)
        if (
          this.event !== undefined &&
          object.type === 'Identifier' &&
          name(object) === this.event &&
          field !== 'contentOffset'
        )
          return this.step(['event', field])
        if (
          this.event !== undefined &&
          object.type === 'MemberExpression' &&
          node(object.object).type === 'Identifier' &&
          name(object.object) === this.event &&
          key(object, object.property) === 'contentOffset' &&
          (field === 'x' || field === 'y')
        )
          return this.step(['event', `contentOffset.${field}`])
        throw new Unsupported()
      }
      case 'UnaryExpression':
        if (expression.operator !== '-') throw new Unsupported()
        return this.step(['op', 'neg', this.value(node(expression.argument))])
      case 'BinaryExpression': {
        const op = BINARY[String(expression.operator)]
        if (!op) throw new Unsupported()
        return this.step([
          'op',
          op,
          this.value(node(expression.left)),
          this.value(node(expression.right)),
        ])
      }
      case 'ConditionalExpression':
        return this.step([
          'op',
          'select',
          this.test(node(expression.test)),
          this.value(node(expression.consequent)),
          this.value(node(expression.alternate)),
        ])
      case 'CallExpression':
        return this.call(expression)
    }
    throw new Unsupported()
  }

  call(expression: Node): number {
    if (expression.optional === true) throw new Unsupported()
    const callee = node(expression.callee)
    const args = nodes(expression.arguments)
    if (args.some((argument) => argument.type === 'SpreadElement'))
      throw new Unsupported()
    if (
      callee.type === 'MemberExpression' &&
      args.length === 0 &&
      node(callee.object).type === 'Identifier' &&
      key(callee, callee.property) === 'get'
    )
      return this.shared(callee.object)
    if (
      callee.type === 'MemberExpression' &&
      node(callee.object).type === 'Identifier' &&
      name(callee.object) === 'Math' &&
      !this.closure.has('Math')
    ) {
      const math = MATH[key(callee, callee.property)]
      if (!math || args.length === 0) throw new Unsupported()
      if (math.arity !== 'any' && args.length !== math.arity) throw new Unsupported()
      const values = args.map((argument) => this.value(argument))
      if (math.arity === 1) return this.step(['op', math.op, values[0]!])
      return values
        .slice(1)
        .reduce((a, b) => this.step(['op', math.op, a, b]), values[0]!)
    }
    if (callee.type !== 'Identifier') throw new Unsupported()
    const slot = this.slot(callee)
    if (args.length === 3 && args[1]!.type !== 'ArrayExpression')
      return this.step([
        'clamp',
        slot,
        this.value(args[0]!),
        this.value(args[1]!),
        this.value(args[2]!),
      ])
    if (args.length === 3 || args.length === 4) {
      const inputs = this.list(args[1])
      const outputs = this.list(args[2])
      if (inputs.length < 2 || inputs.length !== outputs.length) throw new Unsupported()
      return this.step([
        'interpolate',
        slot,
        this.value(args[0]!),
        inputs,
        outputs,
        this.extrapolation(args[3]),
      ])
    }
    throw new Unsupported()
  }
}

// `const [a, b] = this.__closure` names each closure slot
function closureSlots(statement: Node): Map<string, number> | undefined {
  if (statement.type !== 'VariableDeclaration') return undefined
  const [declarator] = nodes(statement.declarations)
  if (nodes(statement.declarations).length !== 1 || !declarator) return undefined
  const init = declarator.init === null ? undefined : node(declarator.init)
  if (
    !init ||
    init.type !== 'MemberExpression' ||
    node(init.object).type !== 'ThisExpression' ||
    key(init, init.property) !== '__closure'
  )
    return undefined
  const pattern = node(declarator.id)
  if (pattern.type !== 'ArrayPattern') throw new Unsupported()
  const slots = new Map<string, number>()
  nodes(pattern.elements).forEach((element, index) => slots.set(name(element), index))
  return slots
}

function styleOutputs(
  recipe: Recipe,
  expression: Node,
  path: string,
  outputs: [string, number][],
): void {
  if (expression.type === 'ObjectExpression') {
    for (const property of nodes(expression.properties)) {
      if (
        property.type !== 'Property' ||
        property.kind !== 'init' ||
        property.method === true
      )
        throw new Unsupported()
      const field = key(property, property.key)
      styleOutputs(
        recipe,
        node(property.value),
        path ? `${path}.${field}` : field,
        outputs,
      )
    }
    return
  }
  if (expression.type === 'ArrayExpression') {
    nodes(expression.elements).forEach((element, index) =>
      styleOutputs(recipe, element, `${path}.${index}`, outputs),
    )
    return
  }
  outputs.push([path, recipe.value(expression)])
}

// the recipe of one worklet's code, as upstream's babel plugin emits it, or undefined when the
// worklet does anything a kernel cannot carry exactly
export function compileWorkletKernel(
  code: string,
  parseProgram: (source: string) => { body: unknown },
): WorkletKernel | undefined {
  try {
    // the code is a function declaration or expression, named or not, as the executable pass reads it
    const program = parseProgram(`(${code})`)
    const [statement] = nodes(program.body)
    if (!statement || statement.type !== 'ExpressionStatement') return undefined
    const fn = node(statement.expression)
    if (fn.type !== 'FunctionExpression' || fn.async === true || fn.generator === true)
      return undefined
    const params = nodes(fn.params)
    const body = nodes(node(fn.body).body)
    const slots = body[0] ? closureSlots(body[0]) : undefined
    const statements = slots ? body.slice(1) : body
    if (params.length === 0) {
      const recipe = new Recipe(slots ?? new Map(), undefined)
      for (const [index, item] of statements.entries()) {
        if (item.type === 'ReturnStatement' && index === statements.length - 1) {
          const outputs: [string, number][] = []
          const returned = node(item.argument)
          if (returned.type !== 'ObjectExpression') {
            const output = recipe.value(returned)
            return { kind: 'scalar', steps: recipe.steps, output }
          }
          styleOutputs(recipe, returned, '', outputs)
          if (outputs.length === 0) return undefined
          return { kind: 'style', steps: recipe.steps, outputs }
        }
        declareLocals(recipe, item)
      }
      return undefined
    }
    if (params.length > 2) return undefined
    const recipe = new Recipe(slots ?? new Map(), name(params[0]))
    const writes: [number, number][] = []
    for (const [index, item] of statements.entries()) {
      if (item.type === 'VariableDeclaration') {
        declareLocals(recipe, item)
        continue
      }
      if (
        params.length === 1 &&
        item.type === 'ReturnStatement' &&
        index === statements.length - 1 &&
        writes.length === 0
      ) {
        const output = recipe.value(node(item.argument))
        return { kind: 'scalar', steps: recipe.steps, output }
      }
      if (item.type !== 'ExpressionStatement') return undefined
      const write = handlerWrite(recipe, node(item.expression))
      if (!write) return undefined
      recipe.written.set(write[0], write[1])
      writes.push(write)
    }
    if (writes.length === 0) return undefined
    return { kind: 'handler', steps: recipe.steps, writes }
  } catch (error) {
    if (error instanceof Unsupported) return undefined
    throw error
  }
}

// the closure slot and step of one shared value write: `sv.value = x`, `sv.value += x` (a read,
// then the write) or `sv.set(x)`, which upstream's mutable turns into `sv.value = x` for any
// value that is not a function, as every step is
function handlerWrite(recipe: Recipe, expression: Node): [number, number] | undefined {
  if (expression.type === 'CallExpression') {
    const callee = node(expression.callee)
    const args = nodes(expression.arguments)
    if (
      expression.optional === true ||
      callee.type !== 'MemberExpression' ||
      key(callee, callee.property) !== 'set' ||
      args.length !== 1 ||
      args[0]!.type === 'SpreadElement'
    )
      return undefined
    return [recipe.slot(callee.object), recipe.value(args[0]!)]
  }
  if (expression.type !== 'AssignmentExpression') return undefined
  const target = node(expression.left)
  if (target.type !== 'MemberExpression' || key(target, target.property) !== 'value')
    return undefined
  const slot = recipe.slot(target.object)
  const value = recipe.value(node(expression.right))
  if (expression.operator === '=') return [slot, value]
  const op = BINARY[String(expression.operator).slice(0, -1)]
  if (!op || !String(expression.operator).endsWith('=')) return undefined
  return [slot, recipe.step(['op', op, recipe.shared(target.object), value])]
}

function declareLocals(recipe: Recipe, item: Node): void {
  if (item.type !== 'VariableDeclaration' || item.kind !== 'const')
    throw new Unsupported()
  for (const declarator of nodes(item.declarations)) {
    const local = name(declarator.id)
    if (recipe.closure.has(local) || recipe.locals.has(local)) throw new Unsupported()
    recipe.locals.set(local, recipe.value(node(declarator.init)))
  }
}
