import {
  useContext,
  useImperativeHandle,
  useLayoutEffect,
  useState,
  type DependencyList,
  type Ref,
} from 'react'
import { DOMBridgeContext } from './context'
import {
  deserializeError,
  DOMBridgeError,
  serializeData,
  serializeError,
} from './serialize'
import type { DOMImperativeHandle, DOMValue } from './types'

export type {
  DOMAction,
  DOMError,
  DOMErrorEvent,
  DOMImperativeHandle,
  DOMLoadEvent,
  DOMProps,
  DOMValue,
} from './types'

type Method = (args: DOMValue[]) => unknown
type Methods = Map<string, Method>

class HandleLifetime {
  private methods: Methods | undefined
  private pending = new Set<(error: Error) => void>()

  commit(methods: Methods) {
    this.methods = methods
  }

  dispose() {
    this.methods = undefined
    for (const reject of this.pending) reject(this.disposedError())
    this.pending.clear()
  }

  private disposedError() {
    return new DOMBridgeError('DOM handle is disposed', 'DOM_DISPOSED')
  }

  call(name: string, args: unknown[]) {
    return new Promise<DOMValue | void>((resolve, reject) => {
      if (!this.methods) throw this.disposedError()
      const method = this.methods.get(name)
      if (!method)
        throw new DOMBridgeError(
          `DOM method ${name} is unavailable`,
          'DOM_METHOD_UNAVAILABLE',
        )
      const input = args.map((arg, index) => serializeData(arg, `arguments[${index}]`))
      this.pending.add(reject)
      void Promise.resolve()
        .then(() => {
          if (!this.pending.has(reject)) return
          return method(input)
        })
        .then((value) =>
          value === undefined ? undefined : serializeData(value, 'result'),
        )
        .then(
          (value) => {
            if (this.pending.delete(reject)) resolve(value)
          },
          (error) => {
            if (this.pending.delete(reject))
              reject(deserializeError(serializeError(error)))
          },
        )
    })
  }
}

function bind<T extends object>(
  lifetime: HandleLifetime,
  target: T,
  deps: DependencyList,
) {
  const methods: Methods = new Map()
  const wrapped: T & DOMImperativeHandle = Object.create(null)
  for (const name of Object.keys(target)) {
    const method: unknown = Object.getOwnPropertyDescriptor(target, name)?.value
    if (name === 'then' || typeof method !== 'function')
      throw new DOMBridgeError(`Invalid DOM imperative method ${name}`)
    methods.set(name, (args) => Reflect.apply(method, target, args))
    Object.defineProperty(wrapped, name, {
      enumerable: true,
      value: (...args: unknown[]) => lifetime.call(name, args),
    })
  }
  return { deps, methods, wrapped }
}

export function useDOMImperativeHandle<
  T extends { [Key in keyof T]: (...args: never[]) => Promise<DOMValue | void> },
>(ref: Ref<T> | undefined, factory: () => T, deps: DependencyList) {
  const bridge = useContext(DOMBridgeContext)
  const [lifetime] = useState(() => new HandleLifetime())
  const [binding, setBinding] = useState(() => bind(lifetime, factory(), deps))
  if (
    deps.length !== binding.deps.length ||
    deps.some((value, index) => !Object.is(value, binding.deps[index]))
  )
    setBinding(bind(lifetime, factory(), deps))

  useLayoutEffect(() => () => lifetime.dispose(), [bridge, lifetime])
  useLayoutEffect(() => {
    lifetime.commit(binding.methods)
    return bridge?.setHandle(binding.wrapped)
  }, [binding, bridge, lifetime])
  useImperativeHandle(ref, () => binding.wrapped, [binding])
}
