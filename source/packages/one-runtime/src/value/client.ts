import {
  KernelBuilder,
  KERNEL_EXTRAPOLATION,
  KERNEL_INPUT,
  KERNEL_OP,
  type KernelInstruction,
} from './kernel-client'
import {
  kernelRecord,
  resolveSource,
  prepareSource,
  rebindSource,
  sampleSource,
  linkedSource,
  MotionProperty,
  type InterpolationOptions,
  type MotionSource,
  type KernelSource,
  type KernelOutputs,
  type PreparedSource,
  type RGBA,
} from './motion'
import type { Value as OneValue } from '../../../one-v3/src/platform/valueContract'
import type { Kernel } from '../kernel/kernel'
export {
  timing,
  spring,
  MotionProperty,
  type MotionSource,
  type KernelSource,
  type RGBA,
} from './motion'
import { useSyncExternalStore } from 'react'
import { LAYOUT_LENGTH_KEYS } from '../core/style/layout-keys'
import { isStyleKey, styleField, styleKeyOf, type StyleKey } from '../core/style/schema'
import { STYLE_SCHEMA } from '../core/style/style-schema'
import { styleRecord, utf8, type StyleEntry } from '../web/client'
import { StyleUnit, type PeachCore, type PeachNode } from '../web/coreContract'
import { valueBackend, valueRecord, type ValueData, type ValueBackend } from './transport'

type Attachment = {
  backend: ValueBackend
  id: bigint
  kind: ValueData['kind']
  readers: number
  nativeWriters: number
  owned: boolean
  inputs: Map<Value<unknown>, Attachment>
  // what this slot last received. a derived value's published copy goes stale
  // while nothing reads it, so a slot made after that is compared with its own value.
  sent?: unknown
}
type StyleData = { record: readonly StyleEntry[] }
let collecting: Set<Value<unknown>> | null = null
let scheduled = false
let flushing = false
let pending = new Set<Value<unknown>>()
const changed = new Set<Value<unknown>>()
const frameValues = new Set<Value<unknown>>()
const observedValues = new Set<Value<unknown>>()
let observedSyncPending: Set<Value<unknown>> | undefined
let observedSyncQueued = false
let batchExprMemo: Map<Value<unknown>, number> | undefined
let batchObservePending: Set<Value<unknown>> | undefined
let batchBindingDepth = 0
let requestFrame: ((sample: () => void) => number) | undefined =
  typeof globalThis.requestAnimationFrame === 'function'
    ? (sample) => globalThis.requestAnimationFrame(sample)
    : undefined
let framePending = false

export function sampleValuesOnFrames(request: typeof requestFrame) {
  requestFrame = request
}

function flushObservedSync() {
  observedSyncQueued = false
  const ready = observedSyncPending
  observedSyncPending = undefined
  if (!ready?.size) return
  for (const source of ready) {
    if (observedValues.has(source)) source.get()
  }
  flushValues()
}

function queueObservedSync(source: Value<unknown>) {
  observedSyncPending ??= new Set()
  observedSyncPending.add(source)
  if (observedSyncQueued) return
  observedSyncQueued = true
  queueMicrotask(flushObservedSync)
}

export function sampleObservedValues(): void {
  if (!observedValues.size) return
  for (const source of observedValues) source.get()
  flushValues()
}

function sampleFrame() {
  framePending = false
  for (const source of frameValues) source.get()
  flushValues()
  scheduleFrame()
}

function scheduleFrame() {
  if (!requestFrame || !frameValues.size || framePending) return
  framePending = true
  requestFrame(sampleFrame)
}

export type NumericInput = number | Value<number>
export type BinaryNumericOp =
  | typeof KERNEL_OP.add
  | typeof KERNEL_OP.sub
  | typeof KERNEL_OP.mul
  | typeof KERNEL_OP.div
  | typeof KERNEL_OP.min
  | typeof KERNEL_OP.max
  | typeof KERNEL_OP.gt
  | typeof KERNEL_OP.gte
export type NumericExpr =
  | {
      readonly op: BinaryNumericOp
      readonly a: NumericInput
      readonly b: NumericInput
    }
  | {
      readonly op: typeof KERNEL_OP.abs | typeof KERNEL_OP.exp
      readonly a: NumericInput
    }
  | {
      readonly op: typeof KERNEL_OP.interpolate
      readonly input: Value<number>
      readonly inputRange: readonly number[]
      readonly outputRange: readonly number[]
      readonly left: number
      readonly right: number
    }

function evaluateBinary(op: BinaryNumericOp, a: number, b: number): number {
  switch (op) {
    case KERNEL_OP.add:
      return a + b
    case KERNEL_OP.sub:
      return a - b
    case KERNEL_OP.mul:
      return a * b
    case KERNEL_OP.div:
      return b === 0 ? 0 : a / b
    case KERNEL_OP.min:
      return Math.min(a, b)
    case KERNEL_OP.max:
      return Math.max(a, b)
    case KERNEL_OP.gt:
      return a > b ? 1 : 0
    case KERNEL_OP.gte:
      return a >= b ? 1 : 0
  }
}

const FUSED_EXPR_INSTRUCTION_BUDGET = 3072
// apps build the same derived shapes per mounted item, over different leaves.
const preparedKernels = new Map<string, { prepared: PreparedSource; leaves: number[] }>()
const PREPARED_KERNEL_LIMIT = 256
const shapeNumber = (value: number) => (Object.is(value, -0) ? '-0' : String(value))

function interpolateRange(
  x: number,
  inputRange: readonly number[],
  outputRange: readonly number[],
  left: number,
  right: number,
): number {
  const length = inputRange.length
  let index = 1
  for (; index < length - 1; index++) if (inputRange[index]! >= x) break
  const start = index - 1
  const next = length > 1 ? start + 1 : start
  const inMin = inputRange[start]!
  const inMax = inputRange[next]!
  const outMin = outputRange[start]!
  const outMax = outputRange[next]!
  let result = x
  if (result < inMin) {
    if (left === KERNEL_EXTRAPOLATION.identity) return result
    if (left === KERNEL_EXTRAPOLATION.clamp) result = inMin
  }
  if (result > inMax) {
    if (right === KERNEL_EXTRAPOLATION.identity) return result
    if (right === KERNEL_EXTRAPOLATION.clamp) result = inMax
  }
  if (outMin === outMax) return outMin
  if (inMin === inMax) return x <= inMin ? outMin : outMax
  if (inMin === -Infinity) result = -result
  else if (inMax === Infinity) result = result - inMin
  else result = (result - inMin) / (inMax - inMin)
  if (outMin === -Infinity) return -result
  if (outMax === Infinity) return result + outMin
  return result * (outMax - outMin) + outMin
}

function prepareAnimation(source: KernelSource) {
  const prepared = prepareSource(source)
  const readsClock = source.kernel.code.some(
    ([op, a, , c]) =>
      (op === KERNEL_OP.input && a === KERNEL_INPUT.time) ||
      (op === KERNEL_OP.leaf && c === KERNEL_INPUT.time),
  )
  return { source: prepared, readsClock }
}

const UNINITIALIZED = Symbol('uninitialized')

export class Value<T> {
  private current: unknown
  private published: unknown
  private animation:
    | (ReturnType<typeof prepareAnimation> & {
        settled?: (finished: boolean) => void
        timer?: ReturnType<typeof setTimeout>
      })
    | undefined
  private expr: NumericExpr | undefined
  private dirty = false
  private active = false
  private revision = 0
  private seen = new Map<Value<unknown>, number>()
  private computing = false
  private dependencies = new Set<Value<unknown>>()
  private dependents = new Set<Value<unknown>>()
  private kernelDependents = new Set<Value<unknown>>()
  private listeners = new Set<() => void>()
  private attachments = new Map<PeachCore, Attachment>()
  private observedSlots = new Map<bigint, ValueBackend>()
  private nativeCore: PeachCore | undefined
  private nativeWrite = false
  constructor(
    initial: T | undefined,
    private readonly compute?: () => T,
    private readonly existing?: { core: PeachCore; id: bigint; read(): T },
    expr?: NumericExpr,
  ) {
    anyValueCreated = true
    if (compute) {
      this.current = this.published = UNINITIALIZED
      this.dirty = true
    } else {
      this.current = this.published = initial
    }
    this.expr = expr
  }
  // units per second of the running animation's first channel, so a spring that
  // takes over keeps the motion's speed
  velocity(): number {
    const source =
      this.animation?.source ??
      (this.expr ? prepareSource(this.compileExpr()) : undefined)
    if (!source) return 0
    const now = Date.now()
    const [before] = sampleSource(source, now - 8)
    const [after] = sampleSource(source, now)
    return (after - before) / 0.008
  }
  valueKind(): 'number' | 'color' | 'other' {
    if (this.expr) return 'number'
    const current =
      this.compute && (this.dirty || !this.active) ? this.get() : this.current
    if (typeof current === 'number') return 'number'
    if (
      Array.isArray(current) &&
      current.length === 4 &&
      current.every((part) => typeof part === 'number')
    )
      return 'color'
    return 'other'
  }
  private exprInputs(): readonly Value<number>[] {
    const expr = this.expr
    if (!expr) return []
    if (expr.op === KERNEL_OP.interpolate) return [expr.input]
    const inputs: Value<number>[] = []
    if (typeof expr.a !== 'number') inputs.push(expr.a)
    if ('b' in expr && typeof expr.b !== 'number') inputs.push(expr.b)
    return inputs
  }
  private evaluateExpr(memo: Map<Value<unknown>, number>): number {
    const cached = memo.get(this)
    if (cached !== undefined) return cached
    if (this.computing) throw new Error('cyclic derived value')
    const expr = this.expr
    if (!expr || this.attachments.size) {
      const value = this.get()
      if (typeof value !== 'number') throw new Error('kernel value must remain numeric')
      memo.set(this, value)
      return value
    }
    this.computing = true
    const outer = collecting
    collecting = null
    let result: number
    try {
      const read = (input: NumericInput): number => {
        if (typeof input === 'number') return input
        const seen = memo.get(input)
        if (seen !== undefined) return seen
        if (input.expr && !input.attachments.size) return input.evaluateExpr(memo)
        const value = input.get()
        if (typeof value !== 'number') throw new Error('kernel value must remain numeric')
        memo.set(input, value)
        return value
      }
      if (expr.op === KERNEL_OP.interpolate) {
        result = interpolateRange(
          read(expr.input),
          expr.inputRange,
          expr.outputRange,
          expr.left,
          expr.right,
        )
      } else if ('b' in expr) {
        result = evaluateBinary(expr.op, read(expr.a), read(expr.b))
      } else {
        const a = read(expr.a)
        result = expr.op === KERNEL_OP.abs ? Math.abs(a) : Math.exp(a)
      }
    } finally {
      this.computing = false
      collecting = outer
    }
    if (!Number.isFinite(result)) throw new Error('nonfinite kernel source output')
    memo.set(this, result)
    if (!Object.is(result, this.current)) {
      this.current = result
      this.revision++
      this.invalidate()
      schedule()
    }
    return result
  }
  // compileExpr is a pure function of this key, so a repeated shape reuses its
  // prepared kernel. the walk visits a superset of compileExpr's nodes, and
  // `leaves` maps compileExpr's inputs into the walk's leaf order.
  private prepareKernel(core: PeachCore): PreparedSource {
    const walked: Value<number>[] = []
    const ids = new Map<Value<number>, number>()
    let key = ''
    let steps = 0
    const visit = (input: NumericInput): boolean => {
      if (++steps >= FUSED_EXPR_INSTRUCTION_BUDGET) return false
      if (typeof input === 'number') {
        key += shapeNumber(input) + ','
        return true
      }
      const id = ids.get(input)
      if (id !== undefined) {
        key += '@' + id + ','
        return true
      }
      ids.set(input, ids.size)
      const expr = input.expr
      if (!expr || input.attachments.has(core)) {
        walked.push(input)
        key += 'L,'
        return true
      }
      return visitExpr(expr)
    }
    const visitExpr = (expr: NumericExpr): boolean => {
      if (expr.op === KERNEL_OP.interpolate) {
        key += `i${expr.left}:${expr.right}[${expr.inputRange.map(shapeNumber)}|${expr.outputRange.map(shapeNumber)}](`
        if (!visit(expr.input)) return false
      } else {
        key += expr.op + '('
        if (!visit(expr.a) || ('b' in expr && !visit(expr.b))) return false
      }
      key += '),'
      return true
    }
    if (!visitExpr(this.expr!)) return prepareSource(this.compileExpr(core))
    const cached = preparedKernels.get(key)
    if (cached) {
      preparedKernels.delete(key)
      preparedKernels.set(key, cached)
      return rebindSource(
        cached.prepared,
        cached.leaves.map((index) => walked[index]!),
      )
    }
    const prepared = prepareSource(this.compileExpr(core))
    const leaves = (prepared.inputs ?? []).map((input) => walked.indexOf(input))
    // the cached entry holds no values, so it keeps no unmounted graph alive.
    preparedKernels.set(key, { prepared: rebindSource(prepared, []), leaves })
    if (preparedKernels.size > PREPARED_KERNEL_LIMIT)
      preparedKernels.delete(preparedKernels.keys().next().value!)
    return prepared
  }
  private compileExpr(core?: PeachCore): KernelSource {
    const code: KernelInstruction[] = []
    const pool: number[] = []
    const constants = new Map<number, number>()
    const constantAt = (index: number) => {
      const instruction = code[index]!
      return instruction[0] === KERNEL_OP.constant ? instruction[4] : undefined
    }
    let negZeroIndex = -1
    const leafInputs: Value<number>[] = []
    const compiled = new Map<Value<number>, number>()
    const emitConst = (value: number): number => {
      if (!Number.isFinite(value)) throw new Error('invalid kernel source')
      if (Object.is(value, -0)) {
        if (negZeroIndex >= 0) return negZeroIndex
        negZeroIndex = code.length
        code.push([KERNEL_OP.constant, 0, 0, 0, value])
        return negZeroIndex
      }
      const existing = constants.get(value)
      if (existing !== undefined) return existing
      const index = code.length
      code.push([KERNEL_OP.constant, 0, 0, 0, value])
      constants.set(value, index)
      return index
    }
    const emitExpr = (expr: NumericExpr): number => {
      if (expr.op === KERNEL_OP.interpolate) {
        const source = emit(expr.input)
        const cs = constantAt(source)
        if (cs !== undefined) {
          return emitConst(
            interpolateRange(
              cs,
              expr.inputRange,
              expr.outputRange,
              expr.left,
              expr.right,
            ),
          )
        }
        const table = pool.length
        for (let i = 0; i < expr.inputRange.length; i++) {
          const n = expr.inputRange[i]!
          if (!Number.isFinite(n)) throw new Error('invalid kernel source')
          pool.push(n)
        }
        for (let i = 0; i < expr.outputRange.length; i++) {
          const n = expr.outputRange[i]!
          if (!Number.isFinite(n)) throw new Error('invalid kernel source')
          pool.push(n)
        }
        const index = code.length
        code.push([
          KERNEL_OP.interpolate,
          source,
          table,
          expr.inputRange.length,
          expr.left * 4 + expr.right,
        ])
        return index
      }
      if ('b' in expr) {
        if (typeof expr.a === 'number' && typeof expr.b === 'number') {
          return emitConst(evaluateBinary(expr.op, expr.a, expr.b))
        }
        if (expr.op === KERNEL_OP.add) {
          if (expr.a === 0) return emit(expr.b)
          if (expr.b === 0) return emit(expr.a)
        } else if (expr.op === KERNEL_OP.sub) {
          if (expr.b === 0) return emit(expr.a)
        } else if (expr.op === KERNEL_OP.mul) {
          if (expr.a === 1) return emit(expr.b)
          if (expr.b === 1) return emit(expr.a)
          if (expr.a === 0 || expr.b === 0) return emitConst(0)
        } else if (expr.op === KERNEL_OP.div) {
          if (expr.b === 1) return emit(expr.a)
          if (expr.b === 0 || expr.a === 0) return emitConst(0)
        }
        const a = emit(expr.a)
        const b = emit(expr.b)
        const ca = constantAt(a)
        const cb = constantAt(b)
        if (ca !== undefined && cb !== undefined) {
          return emitConst(evaluateBinary(expr.op, ca, cb))
        }
        if (expr.op === KERNEL_OP.add) {
          if (ca === 0) return b
          if (cb === 0) return a
        } else if (expr.op === KERNEL_OP.sub) {
          if (cb === 0) return a
          if (a === b) return emitConst(0)
        } else if (expr.op === KERNEL_OP.mul) {
          if (ca === 1) return b
          if (cb === 1) return a
          if (ca === 0 || cb === 0) return emitConst(0)
        } else if (expr.op === KERNEL_OP.div) {
          if (cb === 1) return a
          if (cb === 0 || ca === 0) return emitConst(0)
        } else if ((expr.op === KERNEL_OP.min || expr.op === KERNEL_OP.max) && a === b) {
          return a
        }
        const index = code.length
        code.push([expr.op, a, b, 0, 0])
        return index
      }
      if (typeof expr.a === 'number') {
        return emitConst(expr.op === KERNEL_OP.abs ? Math.abs(expr.a) : Math.exp(expr.a))
      }
      const a = emit(expr.a)
      const ca = constantAt(a)
      if (ca !== undefined) {
        return emitConst(expr.op === KERNEL_OP.abs ? Math.abs(ca) : Math.exp(ca))
      }
      const index = code.length
      code.push([expr.op, a, 0, 0, 0])
      return index
    }
    const emit = (input: NumericInput): number => {
      if (typeof input === 'number') return emitConst(input)
      const existing = compiled.get(input)
      if (existing === -1) throw new Error('cyclic derived value')
      if (existing !== undefined) return existing
      const expr = input.expr
      if (
        expr &&
        !(core && input.attachments.has(core)) &&
        code.length < FUSED_EXPR_INSTRUCTION_BUDGET
      ) {
        compiled.set(input, -1)
        const index = emitExpr(expr)
        compiled.set(input, index)
        return index
      }
      const index = code.length
      code.push([KERNEL_OP.input, leafInputs.push(input), 0, 0, 0])
      compiled.set(input, index)
      return index
    }
    const output = emitExpr(this.expr!)
    return { kernel: { code, pool }, outputs: output, inputs: leafInputs }
  }
  get(): T
  get(): unknown {
    // a flush propagates the sampled value through the dependency chain.
    if (this.expr && !this.animation && !this.attachments.size) {
      const next = this.evaluateExpr(batchExprMemo ?? new Map())
      if (!Object.is(next, this.current)) {
        this.current = next
        this.revision++
        this.invalidate()
        schedule()
      }
      collecting?.add(this)
      return next
    }
    if (
      (this.animation || (this.nativeCore && !this.nativeWrite)) &&
      !(flushing && this.attachments.size)
    ) {
      if (this.computing) throw new Error('cyclic derived value')
      this.computing = true
      const outer = collecting
      collecting = null
      let data: ValueData
      try {
        const attachment = this.attachments.values().next().value
        data = attachment
          ? attachment.backend.get(attachment.id)
          : { kind: 0, numbers: sampleSource(this.animation!.source, Date.now()) }
      } finally {
        this.computing = false
        collecting = outer
      }
      if (data.kind !== 0) throw new Error('kernel value must remain numeric')
      const next = numericSnapshot(data, this.current)
      if (!Object.is(next, this.current)) {
        this.current = next
        this.revision++
        this.invalidate()
        // a sampled value notifies with its next frame or native sample; flushing on a read
        // would wake a listener that reads it again, and again, for the whole animation
        if (!frameValues.has(this) && !observedValues.has(this)) schedule()
      }
    }
    if (this.existing && !flushing) {
      const next = this.existing.read()
      if (!Object.is(next, this.current)) {
        this.current = next
        this.revision++
        this.invalidate()
        schedule()
      }
    }
    collecting?.add(this)
    if (this.compute && (this.dirty || !this.active)) this.evaluate()
    return this.current
  }
  set(next: T, forceUpdate = false): void {
    if (this.animation || this.expr) this.stopAnimation()
    if (this.compute || this.existing)
      throw new Error('a derived or platform value is read-only')
    if (this.nativeCore) this.get()
    if (forceUpdate || !Object.is(this.current, next)) this.write(next)
  }
  private write(next: T | number): void {
    batchExprMemo?.clear()
    if (this.nativeCore) this.nativeWrite = true
    this.current = next
    this.revision++
    this.invalidate()
    schedule()
  }
  sampleGesture(next: T): void {
    if (!this.animation && !this.expr) this.set(next)
  }
  sampleScroll(next: T): void {
    if (!this.animation && !this.expr) this.set(next)
  }
  // resolves true when a timing or spring comes to rest, false when a set,
  // another source or stopAnimation replaces it first
  setSource(source: MotionSource | OneValue<number>): Promise<boolean> {
    if (this.compute || this.existing)
      throw new Error('derived or platform sources cannot be replaced')
    const current = this.get()
    if (typeof current !== 'number' && !Array.isArray(current))
      throw new Error('kernel sources require numeric values')
    const clock = Date.now()
    const resolved =
      'kind' in source || 'kernel' in source
        ? resolveSource(source, typeof current === 'number' ? current : current[0], clock)
        : linkedSource(requireNativeValue(source))
    const running: NonNullable<Value<T>['animation']> = prepareAnimation(resolved)
    const prepared = running.source
    const inputs = [...(prepared.inputs ?? [])],
      visited = new Set<Value<unknown>>()
    while (inputs.length) {
      const input = inputs.pop()!
      if (input === this) throw new Error('cyclic derived value')
      if (visited.has(input)) continue
      visited.add(input)
      inputs.push(...(input.animation?.source.inputs ?? []), ...input.exprInputs())
    }
    const initial = this.attachments.size ? undefined : sampleSource(prepared, Date.now())
    this.interrupt()
    batchExprMemo?.clear()
    this.unlinkKernelInputs()
    this.expr = undefined
    this.animation = running
    if (this.active) this.linkKernelInputs()
    this.observeFrame()
    if (initial)
      this.current = numericSnapshot({ kind: 0, numbers: initial }, this.current)
    for (const [core, attachment] of this.attachments) {
      this.replaceSource(core, attachment)
    }
    return new Promise((resolve) => {
      running.settled = resolve
      const settle = resolved.settle
      if (!settle) return
      const finish = () => {
        if (this.animation !== running) return
        running.settled = undefined
        this.stopAnimation()
        this.write(settle.to)
        resolve(true)
      }
      running.timer = setTimeout(
        () => {
          if (this.animation !== running) return
          // an attached kernel starts at presentation. let its final frame run
          // before detaching if the wall clock reached the deadline first.
          if (requestFrame && this.attachments.size && this.get() !== settle.to)
            requestFrame(finish)
          else finish()
        },
        Math.max(0, settle.at - Date.now()),
      )
    })
  }
  private interrupt(): void {
    if (!this.animation) return
    clearTimeout(this.animation.timer)
    this.animation.settled?.(false)
    this.animation.settled = undefined
  }
  animate(kernel: Kernel, output: number): void {
    void this.setSource({ kernel, outputs: output })
  }
  stopAnimation(): void {
    if (!this.animation && !this.expr) return
    this.interrupt()
    for (const attachment of this.attachments.values())
      attachment.backend.source(attachment.id, new Uint8Array())
    this.get()
    batchExprMemo?.clear()
    this.unlinkKernelInputs()
    this.animation = undefined
    this.expr = undefined
    this.observeFrame()
    for (const [core, attachment] of this.attachments) {
      for (const input of attachment.inputs.keys()) input.detach(core)
      attachment.inputs.clear()
    }
  }
  private replaceSource(core: PeachCore, attachment: Attachment): void {
    if (!this.animation) return
    const inputs = new Map<Value<unknown>, Attachment>()
    const ids: bigint[] = []
    try {
      for (const input of this.animation.source.inputs ?? []) {
        const attached =
          inputs.get(input) ?? attachment.inputs.get(input) ?? input.attach(core)
        inputs.set(input, attached)
        ids.push(attached.id)
      }
      attachment.backend.source(
        attachment.id,
        kernelRecord(this.animation.source, ids, Date.now()),
      )
    } catch (error) {
      for (const input of inputs.keys()) {
        if (!attachment.inputs.has(input)) input.detach(core)
      }
      throw error
    }
    for (const input of attachment.inputs.keys())
      if (!inputs.has(input)) input.detach(core)
    attachment.inputs = inputs
  }
  private linkKernelInputs(): void {
    const inputs = this.animation?.source.inputs
    if (inputs) {
      for (let i = 0; i < inputs.length; i++) inputs[i]!.kernelDependents.add(this)
      return
    }
    const expr = this.expr
    if (!expr) return
    if (expr.op === KERNEL_OP.interpolate) {
      expr.input.kernelDependents.add(this)
      return
    }
    if (typeof expr.a !== 'number') expr.a.kernelDependents.add(this)
    if ('b' in expr && typeof expr.b !== 'number') expr.b.kernelDependents.add(this)
  }
  private unlinkKernelInputs(): void {
    const inputs = this.animation?.source.inputs
    if (inputs) {
      for (let i = 0; i < inputs.length; i++) inputs[i]!.kernelDependents.delete(this)
      return
    }
    const expr = this.expr
    if (!expr) return
    if (expr.op === KERNEL_OP.interpolate) {
      expr.input.kernelDependents.delete(this)
      return
    }
    if (typeof expr.a !== 'number') expr.a.kernelDependents.delete(this)
    if ('b' in expr && typeof expr.b !== 'number') expr.b.kernelDependents.delete(this)
  }
  private needsClockSampling(visited?: Set<Value<unknown>>): boolean {
    if (visited) {
      if (visited.has(this)) return false
      visited.add(this)
    } else if (this.animation || this.expr) {
      visited = new Set([this])
    }
    if (this.animation) {
      const { readsClock, source } = this.animation
      if (readsClock) return true
      const inputs = source.inputs
      if (inputs) {
        for (let i = 0; i < inputs.length; i++)
          if (inputs[i]!.needsClockSampling(visited)) return true
      }
      return false
    }
    const expr = this.expr
    if (expr) {
      if (expr.op === KERNEL_OP.interpolate) return expr.input.needsClockSampling(visited)
      if (typeof expr.a !== 'number' && expr.a.needsClockSampling(visited)) return true
      if ('b' in expr && typeof expr.b !== 'number' && expr.b.needsClockSampling(visited))
        return true
    }
    return false
  }
  private collectNativeSlots(
    slots: Map<bigint, ValueBackend>,
    fallback: { poll: boolean },
    visited?: Set<Value<unknown>>,
  ): void {
    if (visited) {
      if (visited.has(this)) return
      visited.add(this)
    } else if (this.animation || this.expr) {
      visited = new Set([this])
    }
    if (this.existing) {
      const backend = valueBackend(this.existing.core)
      if (backend.observe) slots.set(this.existing.id, backend)
      else fallback.poll = true
    }
    if (this.nativeCore) {
      const attachment = this.attachments.get(this.nativeCore)
      if (attachment) {
        if (attachment.backend.observe) slots.set(attachment.id, attachment.backend)
        else fallback.poll = true
      }
    }
    if (this.animation) {
      const inputs = this.animation.source.inputs
      if (inputs) {
        for (let i = 0; i < inputs.length; i++)
          inputs[i]!.collectNativeSlots(slots, fallback, visited)
      }
    } else if (this.expr) {
      const expr = this.expr
      if (expr.op === KERNEL_OP.interpolate) {
        expr.input.collectNativeSlots(slots, fallback, visited)
      } else {
        if (typeof expr.a !== 'number')
          expr.a.collectNativeSlots(slots, fallback, visited)
        if ('b' in expr && typeof expr.b !== 'number')
          expr.b.collectNativeSlots(slots, fallback, visited)
      }
    }
  }
  static flushBatchObserve(pendingValues: Set<Value<unknown>>): void {
    const visited = new Set<Value<unknown>>()
    for (const source of pendingValues) {
      if (!visited.has(source)) source.observeFrame(visited)
    }
  }
  private observeFrame(visited?: Set<Value<unknown>>): void {
    if (!visited && batchBindingDepth > 0) {
      ;(batchObservePending ??= new Set()).add(this)
      return
    }
    if (visited) {
      if (visited.has(this)) return
      visited.add(this)
    }
    const active = Boolean(this.listeners.size || this.dependents.size)
    if (!active && !this.observedSlots.size && !this.kernelDependents.size) {
      frameValues.delete(this)
      return
    }
    let poll = false
    let nextSlots: Map<bigint, ValueBackend> | undefined
    if (active) {
      poll = this.needsClockSampling()
      const slots = new Map<bigint, ValueBackend>()
      const fallback = { poll: false }
      this.collectNativeSlots(slots, fallback)
      if (fallback.poll) poll = true
      if (slots.size) nextSlots = slots
    }
    if (this.observedSlots.size) {
      for (const [id, backend] of this.observedSlots) {
        if (!nextSlots?.has(id)) {
          backend.observe?.(id, false)
          this.observedSlots.delete(id)
        }
      }
    }
    let added = false
    if (nextSlots) {
      for (const [id, backend] of nextSlots) {
        if (!this.observedSlots.has(id)) {
          if (backend.observe?.(id, true)) {
            backend.sampleObservedValues = sampleObservedValues
            this.observedSlots.set(id, backend)
            added = true
          } else {
            poll = true
          }
        }
      }
    }
    if (this.observedSlots.size) {
      observedValues.add(this)
      if (added) queueObservedSync(this)
    } else {
      observedValues.delete(this)
    }
    if (requestFrame) {
      if (poll) {
        frameValues.add(this)
        scheduleFrame()
      } else frameValues.delete(this)
    }
    if (this.kernelDependents.size) {
      visited ??= new Set([this])
      for (const dependent of this.kernelDependents) {
        if (!visited.has(dependent)) dependent.observeFrame(visited)
      }
    }
  }
  private invalidate(): void {
    if (this.dirty || !this.active) return
    this.dirty = true
    pending.add(this)
    for (const dependent of this.dependents) dependent.invalidate()
  }
  private evaluate(): void {
    if (this.computing) throw new Error('cyclic derived value')
    if (this.dirty && this.active && this.dependencies.size) {
      const outer = collecting
      collecting = null
      this.computing = true
      let same = true
      try {
        for (const input of this.dependencies) {
          input.get()
          if (this.seen.get(input) !== input.revision) same = false
        }
      } finally {
        collecting = outer
        this.computing = false
      }
      if (same) {
        this.dirty = false
        return
      }
    }
    if (this.computing) throw new Error('cyclic derived value')
    this.computing = true
    const previous = collecting,
      dependencies = new Set<Value<unknown>>()
    collecting = dependencies
    let next: T
    try {
      next = this.compute!()
    } finally {
      collecting = previous
      this.computing = false
    }
    let inputsChanged = dependencies.size !== this.dependencies.size
    if (!inputsChanged) {
      for (const input of dependencies) {
        if (!this.dependencies.has(input)) {
          inputsChanged = true
          break
        }
      }
    }
    if (this.active) {
      for (const input of this.dependencies)
        if (!dependencies.has(input)) {
          input.dependents.delete(this)
          input.observeFrame()
          input.deactivate()
        }
      for (const input of dependencies) {
        if (input.dependents.has(this)) continue
        input.dependents.add(this)
        input.activate()
        input.observeFrame()
      }
    }
    this.dependencies = dependencies
    this.seen.clear()
    for (const input of dependencies) this.seen.set(input, input.revision)
    if (this.published === UNINITIALIZED) this.published = next
    else if (!Object.is(this.current, next)) this.revision++
    this.current = next
    this.dirty = false
    if (inputsChanged)
      for (const [core, attachment] of this.attachments) {
        const inputs = new Map<Value<unknown>, Attachment>()
        for (const input of dependencies)
          inputs.set(input, attachment.inputs.get(input) ?? input.attach(core))
        attachment.backend.inputs(
          attachment.id,
          [...inputs.values()].map((input) => input.id),
        )
        for (const input of attachment.inputs.keys())
          if (!inputs.has(input)) input.detach(core)
        attachment.inputs = inputs
      }
  }
  private activate(): void {
    if (this.active) return
    this.active = true
    this.linkKernelInputs()
    if (this.compute) {
      if (!this.dirty && this.dependencies.size) {
        let same = true
        for (const input of this.dependencies) {
          if (this.seen.get(input) !== input.revision) {
            same = false
            break
          }
        }
        if (same) {
          for (const input of this.dependencies) {
            if (input.dependents.has(this)) continue
            input.dependents.add(this)
            input.activate()
            input.observeFrame()
          }
          return
        }
      }
      this.evaluate()
    }
  }
  private deactivate(): void {
    if (this.attachments.size || this.listeners.size || this.dependents.size) return
    this.unlinkKernelInputs()
    for (const input of this.dependencies) {
      input.dependents.delete(this)
      input.observeFrame()
      input.deactivate()
    }
    this.dependencies.clear()
    this.seen.clear()
    this.active = this.dirty = false
    pending.delete(this)
  }
  subscribe = (listener: () => void): (() => void) => {
    this.activate()
    this.listeners.add(listener)
    this.observeFrame()
    return () => {
      this.listeners.delete(listener)
      this.observeFrame()
      this.deactivate()
    }
  }
  private readSnapshot(): T
  private readSnapshot(): unknown {
    return this.animation ? this.current : this.get()
  }
  snapshot = (): T => this.readSnapshot()
  attach(core: PeachCore): Attachment {
    if (this.nativeCore && this.nativeCore !== core)
      throw new Error('a native-written value cannot cross cores')
    if (this.expr && !this.animation) {
      const wasActive = this.active
      if (wasActive) this.unlinkKernelInputs()
      // prepareSource binds the native motion handle on iOS/Android; compiling before
      // activate() avoids linking and immediately unlinking raw expr inputs.
      this.animation = { source: this.prepareKernel(core), readsClock: false }
      if (wasActive) this.linkKernelInputs()
    }
    this.activate()
    let attachment = this.attachments.get(core)
    if (!attachment) {
      const backend = valueBackend(core)
      if (this.existing && this.existing.core !== core)
        throw new Error('an adopted core value cannot cross cores')
      const inputs = new Map<Value<unknown>, Attachment>()
      let kernelIds: bigint[] | undefined
      try {
        if (this.expr && this.animation && !this.dependencies.size) {
          // attach kernel leaf inputs before initial evaluation so derived leaves activate once
          kernelIds = []
          for (const input of this.animation.source.inputs ?? []) {
            let attached = inputs.get(input)
            if (!attached) {
              attached = input.attach(core)
              inputs.set(input, attached)
            }
            kernelIds.push(attached.id)
          }
          const initial = encode(this.evaluateExpr(batchExprMemo ?? new Map()))
          attachment = {
            backend,
            id: backend.create(initial),
            kind: initial.kind,
            readers: 0,
            nativeWriters: 0,
            owned: true,
            inputs,
          }
          backend.source(
            attachment.id,
            kernelRecord(this.animation.source, kernelIds, Date.now()),
          )
          this.attachments.set(core, attachment)
          this.observeFrame()
        } else {
          for (const input of this.dependencies) inputs.set(input, input.attach(core))
          const initial = this.existing ? undefined : encode(this.get())
          attachment = {
            backend,
            id: this.existing?.id ?? backend.create(initial!),
            kind: initial?.kind ?? 0,
            readers: 0,
            nativeWriters: 0,
            owned: !this.existing,
            inputs,
            sent: this.current,
          }
          if (inputs.size)
            backend.inputs(
              attachment.id,
              [...inputs.values()].map((input) => input.id),
            )
          this.attachments.set(core, attachment)
          this.observeFrame()
          if (this.animation) {
            this.replaceSource(core, attachment)
          }
        }
      } catch (error) {
        if (!this.attachments.has(core)) {
          for (const input of inputs.keys()) input.detach(core)
        }
        throw error
      }
    }
    attachment.readers++
    return attachment
  }
  attachGesture(core: PeachCore): { id: bigint; release(): void } {
    if (
      this.compute ||
      this.existing ||
      typeof this.get() !== 'number' ||
      [...this.attachments.keys()].some((owner) => owner !== core)
    )
      throw new Error('gesture outputs require mutable number values on one core')
    const attachment = this.attach(core)
    attachment.nativeWriters++
    this.nativeCore = core
    this.observeFrame()
    return {
      id: attachment.id,
      release: () => {
        if (--attachment.nativeWriters === 0) {
          this.get()
          this.nativeCore = undefined
          this.observeFrame()
        }
        this.detach(core)
      },
    }
  }
  attachScroll(
    core: PeachCore,
    node: PeachNode,
    horizontal: boolean,
  ): { id: bigint; release(): void } {
    if (
      this.compute ||
      this.existing ||
      this.animation ||
      this.expr ||
      typeof this.get() !== 'number' ||
      [...this.attachments.keys()].some((owner) => owner !== core)
    )
      throw new Error('scroll outputs require mutable number values on one core')
    const attachment = this.attach(core)
    attachment.nativeWriters++
    this.nativeCore = core
    this.observeFrame()
    try {
      attachment.backend.bindScroll(attachment.id, node, horizontal)
      this.get()
    } catch (error) {
      if (--attachment.nativeWriters === 0) {
        this.nativeCore = undefined
        this.observeFrame()
      }
      this.detach(core)
      throw error
    }
    let released = false
    return {
      id: attachment.id,
      release: () => {
        if (released) return
        released = true
        attachment.backend.bindScroll(attachment.id, 0, false)
        if (--attachment.nativeWriters === 0) {
          this.get()
          this.nativeCore = undefined
          this.observeFrame()
        }
        this.detach(core)
      },
    }
  }
  detach(core: PeachCore): void {
    const attachment = this.attachments.get(core)
    if (!attachment || --attachment.readers) return
    if (attachment.owned) attachment.backend.release(attachment.id)
    this.attachments.delete(core)
    if (this.expr && !this.attachments.size) {
      this.unlinkKernelInputs()
      this.animation = undefined
      if (this.active) this.linkKernelInputs()
    }
    this.observeFrame()
    for (const input of attachment.inputs.keys()) input.detach(core)
    this.deactivate()
  }
  settle(): void {
    if (this.compute) this.get()
  }
  flush(records: Map<ValueBackend, Uint8Array[]>): void {
    const before = this.published
    if (this.compute) this.get()
    this.dirty = false
    const moved = !Object.is(before, this.current)
    this.published = this.current
    const write = this.nativeWrite
    this.nativeWrite = false
    let encoded: ReturnType<typeof encode> | undefined
    for (const attachment of this.attachments.values()) {
      if (
        !attachment.owned ||
        this.animation ||
        this.expr ||
        (attachment.nativeWriters && !write) ||
        (this.compute && Object.is(attachment.sent, this.current))
      )
        continue
      encoded ??= encode(this.current)
      // opaque slots (kind 3) only track JS dependency graphs in core, and native
      // value slots reject kind transitions with PEACH_E_SCHEMA (status 4), e.g. a
      // variable-length number[] crossing length 4 (RGBA tuple shape).
      if (attachment.kind === 3 || encoded.kind !== attachment.kind) continue
      let list = records.get(attachment.backend)
      if (!list) records.set(attachment.backend, (list = []))
      list.push(valueRecord(attachment.id, encoded))
      attachment.sent = this.current
    }
    if (this.listeners.size && (moved || !this.compute)) changed.add(this)
  }
  collectKernelDependents(into: Set<Value<unknown>>): void {
    for (const dependent of this.kernelDependents) {
      if (into.has(dependent)) continue
      into.add(dependent)
      dependent.collectKernelDependents(into)
    }
  }
  notify(): void {
    for (const listener of this.listeners) listener()
  }
}
function numericSnapshot(
  data: Extract<ValueData, { kind: 0 }>,
  previous: unknown,
): unknown {
  if (!Array.isArray(previous)) return data.numbers[0]
  return previous.length === 4 && data.numbers.every((n, i) => n === previous[i])
    ? previous
    : data.numbers
}
export const value = <T>(initial: T): Value<T> => new Value(initial)
export function derive<T>(compute: () => T): Value<T> {
  // evaluate lazily on first read or attach so discarded renders and mounts never double-compute.
  return new Value<T>(undefined, compute)
}
export function kernelValue(
  kernel: Kernel,
  outputs: number,
  inputs?: readonly Value<number>[],
): Value<number>
export function kernelValue(
  kernel: Kernel,
  outputs: readonly [number, number, number, number],
  inputs?: readonly Value<number>[],
): Value<RGBA>
export function kernelValue(
  kernel: Kernel,
  outputs: KernelOutputs,
  inputs?: readonly Value<number>[],
): Value<number> | Value<RGBA> {
  if (typeof outputs === 'number') {
    const source = value(0)
    void source.setSource({ kernel, outputs, inputs })
    return source
  }
  const source = value<RGBA>([0, 0, 0, 0])
  void source.setSource({ kernel, outputs, inputs })
  return source
}
export function exprValue(expr: NumericExpr): Value<number> {
  return new Value(0, undefined, undefined, expr)
}
const EXTRAPOLATION_SIDE: Record<string, number> = {
  extend: KERNEL_EXTRAPOLATION.extend,
  clamp: KERNEL_EXTRAPOLATION.clamp,
  identity: KERNEL_EXTRAPOLATION.identity,
}
export function interpolate(
  input: Value<number>,
  inputRange: readonly number[],
  outputRange: readonly number[],
  options: InterpolationOptions & { allowRepeatedStops?: boolean } = {},
): Value<number> {
  if (
    inputRange.length < 2 ||
    inputRange.length !== outputRange.length ||
    inputRange.some((n, i) => {
      const previous = inputRange[i - 1] ?? -Infinity
      return (
        !Number.isFinite(n) ||
        n < previous ||
        (n === previous && !options.allowRepeatedStops)
      )
    })
  )
    throw new Error(
      'interpolation ranges must have matching lengths and increasing inputs',
    )
  if (!outputRange.every(Number.isFinite)) throw new Error('invalid kernel source')
  const left = EXTRAPOLATION_SIDE[options.left ?? 'extend']
  const right = EXTRAPOLATION_SIDE[options.right ?? 'extend']
  if (left === undefined || right === undefined) throw new Error('invalid kernel source')
  return exprValue({
    op: KERNEL_OP.interpolate,
    input,
    inputRange: inputRange.slice(),
    outputRange: outputRange.slice(),
    left,
    right,
  })
}
export function bindMotion(
  property: MotionProperty,
  source: Value<number> | Value<RGBA>,
): StyleBinding {
  return { field: (0xffffff00 | property) >>> 0, live: source, unit: StyleUnit.number }
}
const motionStyleFields = new Map<number, number>(
  (['opacity', 'backgroundColor', 'borderColor', 'shadowColor'] as const).map((key) => [
    (0xffffff00 | MotionProperty[key]) >>> 0,
    styleField(key),
  ]),
)
// the style field a binding writes on its node, or undefined when it writes none
export function writtenStyleField(field: number): number | undefined {
  return motionStyleFields.get(field) ?? (styleKeyOf(field) ? field : undefined)
}
const firstTransformChannel = 0xffffff80
const isTransformChannel = (field: number) => field >= firstTransformChannel
export function requireNativeValue<T>(source: OneValue<T>): Value<T> {
  if (source instanceof Value) return source
  throw new Error('expected a native One value')
}

let anyValueCreated = false

export function hasLiveValues(): boolean {
  return anyValueCreated
}

export function isValue(input: unknown): input is Value<unknown> {
  return anyValueCreated && input instanceof Value
}
function isStyleData(input: unknown): input is StyleData {
  return (
    typeof input === 'object' &&
    input !== null &&
    'record' in input &&
    Array.isArray(input.record)
  )
}
function encode(input: unknown): ValueData {
  if (typeof input === 'number') return { kind: 0, numbers: [input, 0, 0, 0] }
  if (typeof input === 'string') return { kind: 1, bytes: utf8(input) }
  if (
    Array.isArray(input) &&
    input.length === 4 &&
    input.every((n) => typeof n === 'number')
  )
    return { kind: 0, numbers: [input[0], input[1], input[2], input[3]] }
  if (isStyleData(input)) return { kind: 2, bytes: styleRecord(input.record) }
  return { kind: 3, bytes: new Uint8Array() }
}
function schedule(): void {
  if (scheduled) return
  scheduled = true
  queueMicrotask(flushValues)
}
export function flushValues(): void {
  scheduled = false
  if (!pending.size && !changed.size) return
  const records = new Map<ValueBackend, Uint8Array[]>()
  const kernelDependents = new Set<Value<unknown>>()
  if (pending.size) {
    const ready = pending
    pending = new Set()
    const wasFlushing = flushing
    flushing = true
    try {
      // derived values switch inputs first: a dropped input releases its core
      // value, so a record taken before the switch would write a stale handle
      for (const source of ready) source.settle()
      for (const source of ready) {
        source.flush(records)
        source.collectKernelDependents(kernelDependents)
      }
    } finally {
      flushing = wasFlushing
    }
  }
  for (const [backend, list] of records) {
    const bytes = new Uint8Array(list.reduce((n, record) => n + record.length, 0))
    let at = 0
    for (const record of list) {
      bytes.set(record, at)
      at += record.length
    }
    backend.write(bytes)
  }
  for (const dependent of kernelDependents) dependent.get()
  for (const source of changed) source.notify()
  changed.clear()
}
export function batchValues(update: () => void): void {
  update()
  flushValues()
}
export function useValue<T>(source: Value<T>): T {
  return useSyncExternalStore(source.subscribe, source.snapshot, source.snapshot)
}
export type StyleBinding = {
  field: number
  live: Value<unknown>
  unit?: StyleEntry['unit']
}
export type ValueStyleEntry = StyleEntry | StyleBinding
export const isStyleBinding = (entry: ValueStyleEntry): entry is StyleBinding =>
  'live' in entry
export function bindStyle<T>(
  key: StyleKey,
  source: Value<T>,
  convert: (input: T) => readonly StyleEntry[],
): StyleBinding {
  const field = styleField(key)
  return {
    field,
    live: derive(() => {
      const record = convert(source.get())
      return {
        record: record.length
          ? record
          : [{ field, unit: StyleUnit.unset, value: [0, 0, 0, 0] } satisfies StyleEntry],
      }
    }),
  }
}
export function bindText(
  core: PeachCore,
  node: PeachNode,
  source: Value<unknown>,
): () => void {
  const attachment = source.attach(core)
  attachment.backend.bindText(node, attachment.id)
  return () => {
    attachment.backend.unbind(node, 0)
    source.detach(core)
  }
}
export function bindStyleValue(
  core: PeachCore,
  node: PeachNode,
  binding: StyleBinding,
): () => void {
  const source = binding.live,
    attachment = source.attach(core)
  attachment.backend.bindStyle(
    node,
    binding.field,
    binding.unit ?? StyleUnit.number,
    attachment.id,
  )
  return () => {
    attachment.backend.unbind(node, binding.field)
    source.detach(core)
  }
}
export function flushBindings(core: PeachCore): void {
  valueBackend(core).flush()
}
export function batchBindings(
  core: PeachCore,
  update: (begin: () => void) => void,
): void {
  let end: (() => void) | undefined
  if (batchBindingDepth++ === 0) batchExprMemo = new Map()
  try {
    update(() => {
      if (end) return
      const backend = valueBackend(core)
      backend.batchBegin()
      end = () => backend.batchEnd()
    })
  } finally {
    if (--batchBindingDepth === 0) {
      batchExprMemo = undefined
      const pendingObserve = batchObservePending
      batchObservePending = undefined
      if (pendingObserve?.size) Value.flushBatchObserve(pendingObserve)
    }
    end?.()
  }
}

export function coreValue(core: PeachCore, id: bigint): Value<number> {
  const data = valueBackend(core).get(id)
  if (data.kind !== 0) throw new Error('platform values must be numeric')
  const source = new Value(data.numbers[0], undefined, {
    core,
    id,
    read() {
      const current = valueBackend(core).get(id)
      if (current.kind !== 0) throw new Error('external numeric value changed kind')
      return current.numbers[0]
    },
  })
  return source
}
export function bindNumber(
  key: StyleKey,
  source: Value<number>,
  unit: StyleUnit = StyleUnit.point,
): StyleBinding {
  return { field: styleField(key), live: source, unit }
}
export function platformValue(core: PeachCore, field: number): Value<number> {
  return coreValue(core, valueBackend(core).platform(field))
}
export const PlatformValue = {
  safeTop: 0,
  safeRight: 1,
  safeBottom: 2,
  safeLeft: 3,
  width: 4,
  height: 5,
  scale: 6,
  dark: 7,
  keyboardX: 8,
  keyboardY: 9,
  keyboardWidth: 10,
  keyboardHeight: 11,
  keyboardProgress: 12,
  keyboardVisible: 13,
} as const

export function styleBindingField(binding: StyleBinding): number {
  if (binding.field < 0xffffff00 || isTransformChannel(binding.field))
    return binding.field
  const property = binding.field & 0xff
  return styleField(
    property <= MotionProperty.rotateZ
      ? 'transform'
      : property === MotionProperty.opacity
        ? 'opacity'
        : property === MotionProperty.backgroundColor
          ? 'backgroundColor'
          : property === MotionProperty.borderColor
            ? 'borderColor'
            : 'shadowColor',
  )
}
export function resolvedValueStyle(
  entries: readonly ValueStyleEntry[] = [],
): StyleEntry[] {
  const ownsMemo = !batchExprMemo
  if (ownsMemo) batchExprMemo = new Map()
  try {
    const bound = new Set(entries.filter(isStyleBinding).map(styleBindingField))
    const channels = entries.filter(
      (entry): entry is StyleBinding =>
        isStyleBinding(entry) && isTransformChannel(entry.field),
    )
    const transform = channels.length ? styleField('transform') : undefined
    let index = 0
    return entries.flatMap((entry): readonly StyleEntry[] => {
      if (!isStyleBinding(entry)) {
        if (bound.has(entry.field)) return []
        if (entry.field !== transform) return [entry]
        const field = firstTransformChannel + index++
        const channel = channels.find((channel) => channel.field === field)
        const current = channel?.live.get()
        return typeof current === 'number'
          ? [
              {
                ...entry,
                value: [current, entry.value[1], entry.value[2], entry.value[3]],
              },
            ]
          : [entry]
      }
      if (isTransformChannel(entry.field)) return []
      const current = entry.live.get()
      if (entry.field >= 0xffffff00) {
        const property = entry.field & 0xff
        if (property <= MotionProperty.rotateZ) {
          if (typeof current !== 'number')
            throw new Error('transform motion must be scalar')
          return [
            {
              field: styleField('transform'),
              unit: transformUnits[property]!,
              value: [current, 0, 0, 0],
            },
          ]
        }
        const field = styleField(
          property === MotionProperty.opacity
            ? 'opacity'
            : property === MotionProperty.backgroundColor
              ? 'backgroundColor'
              : property === MotionProperty.borderColor
                ? 'borderColor'
                : 'shadowColor',
        )
        if (typeof current === 'number')
          return [{ field, unit: StyleUnit.number, value: [current, 0, 0, 0] }]
        if (Array.isArray(current) && current.length === 4)
          return [
            {
              field,
              unit: StyleUnit.number,
              value: [current[0], current[1], current[2], current[3]],
            },
          ]
        throw new Error('color motion must have four channels')
      }
      if (isStyleData(current)) return current.record
      if (Array.isArray(current) && current.length === 4)
        return [
          {
            field: entry.field,
            unit: entry.unit ?? StyleUnit.number,
            value: [current[0], current[1], current[2], current[3]],
          },
        ]
      if (typeof current === 'number')
        return [
          {
            field: entry.field,
            unit: entry.unit ?? StyleUnit.number,
            value: [current, 0, 0, 0],
          },
        ]
      throw new Error('cannot snapshot this style binding')
    })
  } finally {
    if (ownsMemo) batchExprMemo = undefined
  }
}

// the keys the compositor animates without layout; transforms take the css
// transform names and the motion prop's x and y
export const MOTION_PROPERTIES: Record<string, readonly MotionProperty[]> = {
  x: [MotionProperty.translateX],
  y: [MotionProperty.translateY],
  translateX: [MotionProperty.translateX],
  translateY: [MotionProperty.translateY],
  translateZ: [MotionProperty.translateZ],
  scale: [MotionProperty.scaleX, MotionProperty.scaleY],
  scaleX: [MotionProperty.scaleX],
  scaleY: [MotionProperty.scaleY],
  scaleZ: [MotionProperty.scaleZ],
  rotateX: [MotionProperty.rotateX],
  rotateY: [MotionProperty.rotateY],
  rotateZ: [MotionProperty.rotateZ],
  rotate: [MotionProperty.rotateZ],
  opacity: [MotionProperty.opacity],
}
const MOTION_COLORS: Record<string, MotionProperty> = {
  backgroundColor: MotionProperty.backgroundColor,
  borderColor: MotionProperty.borderColor,
  shadowColor: MotionProperty.shadowColor,
}

const numberValue = (source: Value<unknown>): source is Value<number> =>
  source.valueKind() === 'number'
const colorValue = (source: Value<unknown>): source is Value<RGBA> =>
  source.valueKind() === 'color'

const transformUnits: readonly StyleEntry['unit'][] = [
  0, 40, 41, 42, 43, 44, 45, 46, 47, 48,
]

// svg children paint into one vector. the low half indexes transforms in
// authored order, the high half names paint properties in css_vector.cpp.
const vectorField = 0xfffffe00
const vectorPaint: Record<string, number> = {
  opacity: 128,
  strokeDashoffset: 129,
  strokeWidth: 130,
  fillOpacity: 131,
  strokeOpacity: 132,
}

// an element's motion prop: live values bound to its style. transforms, opacity
// and colors move on the compositor; any other numeric style key binds the
// field itself, so a length relays out each frame it changes.
export function motionBindings(
  motion: unknown,
  vectorShape = false,
): StyleBinding[] | undefined {
  if (!motion || typeof motion !== 'object') return undefined
  const bindings: StyleBinding[] = []
  for (const [key, source] of Object.entries(motion)) {
    if (source === undefined) continue
    if (!(source instanceof Value)) throw new Error(`motion.${key} must be a One value`)
    if (vectorShape) {
      if (!numberValue(source))
        throw new Error(`motion.${key} must be a numeric One value`)
      const paint = vectorPaint[key]
      if (paint !== undefined) {
        bindings.push({ field: vectorField + paint, live: source })
      } else {
        const properties = MOTION_PROPERTIES[key]
        if (!properties) throw new Error(`motion does not bind ${key} on an SVG shape`)
        for (const property of properties)
          bindings.push({
            field: vectorField + bindings.length,
            live: source,
            unit: transformUnits[property],
          })
      }
      continue
    }
    const color = MOTION_COLORS[key]
    if (color !== undefined) {
      if (!colorValue(source)) throw new Error(`motion.${key} must be an rgba One value`)
      bindings.push(bindMotion(color, source))
      continue
    }
    if (!numberValue(source)) throw new Error(`motion.${key} must be a numeric One value`)
    const properties = MOTION_PROPERTIES[key]
    if (properties) {
      for (const property of properties) bindings.push(bindMotion(property, source))
      continue
    }
    if (!isStyleKey(key)) throw new Error(`motion does not bind ${key}`)
    const field = STYLE_SCHEMA[key]
    if (field.kind !== 'number' && field.kind !== 'length')
      throw new Error(`motion does not bind ${key}`)
    bindings.push(
      bindNumber(
        key,
        source,
        field.kind === 'length' || LAYOUT_LENGTH_KEYS.has(key)
          ? StyleUnit.point
          : StyleUnit.number,
      ),
    )
  }
  return bindings.length ? bindings : undefined
}
