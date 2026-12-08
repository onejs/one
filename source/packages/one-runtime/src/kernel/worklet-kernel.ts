// a worklet's kernel recipe, which the native compiler compiles: the arithmetic a useAnimatedStyle mapper or a scroll handler worklet
// performs over its closure's slots, which the runtime resolves when it binds the worklet. a
// worklet the recipe cannot carry exactly gets none and runs as javascript.
//
// each step reads only earlier steps:
//   ['number', value]            a literal
//   ['closure', slot]            a closure slot that must hold a finite number
//   ['shared', slot]             the value of the shared value in a closure slot
//   ['event', path]              a field of the handler's event, as 'contentOffset.y'
//   ['op', name, a, b?, c?]      a kernel op by KERNEL_OP name, over earlier steps
//   ['interpolate', slot, x, inputs, outputs, extrapolation]
//                                the closure slot's function must be reanimated's interpolate;
//                                inputs and outputs are steps, extrapolation an Extrapolation
//   ['clamp', slot, x, min, max] the closure slot's function must be reanimated's clamp
// an Extrapolation is a side for both edges or [left, right]; a side is a string or
// ['member', slot, key], a closure object's key, and an absent side extends.
export type WorkletKernelSide = string | readonly ['member', number, string] | null
export type WorkletKernelStep =
  | readonly ['number', number]
  | readonly ['closure', number]
  | readonly ['shared', number]
  | readonly ['event', string]
  | readonly ['op', WorkletKernelOp, number, number?, number?]
  | readonly [
      'interpolate',
      number,
      number,
      readonly number[],
      readonly number[],
      readonly [WorkletKernelSide, WorkletKernelSide],
    ]
  | readonly ['clamp', number, number, number, number]

export type WorkletKernelOp =
  | 'add'
  | 'sub'
  | 'mul'
  | 'quotient'
  | 'neg'
  | 'min'
  | 'max'
  | 'gt'
  | 'gte'
  | 'select'
  | 'abs'
  | 'sqrt'
  | 'exp'
  | 'sin'
  | 'cos'
  | 'pow'

// a mapper returns a style: each output is a style path ('opacity', 'transform.0.translateY')
// and the step that computes it. a handler writes shared values: each write is a closure
// slot and the step it assigns, in order.
export type WorkletKernel =
  | {
      readonly kind: 'scalar'
      readonly steps: readonly WorkletKernelStep[]
      readonly output: number
    }
  | {
      readonly kind: 'style'
      readonly steps: readonly WorkletKernelStep[]
      readonly outputs: readonly (readonly [string, number])[]
    }
  | {
      readonly kind: 'handler'
      readonly steps: readonly WorkletKernelStep[]
      readonly writes: readonly (readonly [number, number])[]
    }

// what a recipe's closure slots hold once its worklet is bound. each answer is undefined when
// the slot holds something a kernel cannot read, and the recipe then does not lower.
export interface WorkletKernelClosure {
  // the instruction that yields the shared value in this slot
  shared(slot: number): number | undefined
  // the finite number in this slot
  number(slot: number): number | undefined
  // which reanimated function this slot holds
  fn(slot: number): 'interpolate' | 'clamp' | undefined
  // the string under `key` of the object in this slot
  member(slot: number, key: string): string | undefined
  // the instruction that yields this field of the handler's event
  event?(path: string): number | undefined
}
