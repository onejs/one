import { afterAll, afterEach, beforeAll, describe, expect, mock, spyOn, test } from 'bun:test'
import { readFileSync } from 'node:fs'
import { renderWithFrame } from '@one/runtime/core/native/runtime-scheduler'
import {
  Activity,
  Component,
  createContext,
  createRef,
  forwardRef,
  isValidElement,
  lazy,
  memo,
  Suspense,
  startTransition,
  use,
  useActionState,
  useCallback,
  useContext,
  useDeferredValue,
  useEffect,
  useId,
  useImperativeHandle,
  useInsertionEffect,
  useLayoutEffect,
  useMemo,
  useOptimistic,
  useReducer,
  useRef,
  useState,
  useSyncExternalStore,
  useTransition,
  type ReactNode,
  type RefObject,
} from 'react'
import * as compilerRuntime from 'react/compiler-runtime'
import {
  clearDevRenders,
  recentDevRenders,
  recordDevRenders,
  renderDiagnosticsActive,
  setDevRenderCapture,
} from '../../src/devMenu/inspect'
import { configureAndroidInput } from '../../../one-runtime/src/core/android/dom-input'
import { configureInput } from '../../../one-runtime/src/core/ios/dom-controls'
import { styleField } from '../../../one-runtime/src/core/style/schema'
import { EVENT_BYTES, readEvents } from '../../../one-runtime/src/core/web/event-record'
import { GeneratedPseudo } from '../../../one-runtime/src/core/web/pcssContract'
import { swiftUISchemaLayouts } from '../../../one-runtime/src/globals/swift-ui-fields'
import { style, styleRecord } from '../../../one-runtime/src/web/client'
import { CommitOp } from '../../../one-runtime/src/web/commit'
import {
  COMMIT_WORDS,
  EventType,
  SliderPart,
  StyleUnit,
  type PeachEvent,
  type PeachNode,
  type SliderParts,
  type SliderThumb,
} from '../../../one-runtime/src/web/coreContract'
import { commitDOMInput } from '../../../one-runtime/src/web/dom-input'
import {
  createRoot as createRuntimeRoot,
  type PeachInstance,
} from '../../../one-runtime/src/web/react-client'
import { checkStylesheet } from '../../src/check/css'
import { summarizeComponentRenders } from '../../src/platform/profiler/reactCommits'
import { createRenderer, startListPreparation } from '../../src/react-runtime/reconciler'
import { runWithInput } from '../../src/react-runtime/renderDiagnostics'
import { runtimeScheduler } from '../../src/react-runtime/scheduler'
import { counterChain, list, sparseCounter } from './fixtures'
import { memoryContainer, memoryHost, textContent } from './memory'
import { createOneRoot } from './one'
import { createStockRoot } from './stock'
import type { HostPreparation, Work } from '../../src/react-runtime/hostContract'
import type { ComponentRender } from '../../src/react-runtime/renderDiagnostics'

function compilerCache(length: number): unknown[] {
  const create: unknown = Reflect.get(compilerRuntime, 'c')
  if (typeof create !== 'function') throw new Error('React Compiler cache is unavailable')
  const cache: unknown = create(length)
  if (!Array.isArray(cache)) throw new Error('Invalid React Compiler cache')
  return cache
}

for (const [renderer, createRoot] of [
  ['React 19.3', createStockRoot],
  ['One', createOneRoot],
] as const) {
  test(`${renderer} preserves keyed host nodes across reorders and commits sparse updates`, () => {
    const container = memoryContainer()
    const root = createRoot(container)
    root.flush(() => root.render(list(4)))
    const first = container.children[0]?.children[0]
    root.flush(() => root.render(list(4, true)))
    expect(container.children[0]?.children[3]).toBe(first)
    expect(textContent(container)).toBe('3210')
    const chain = counterChain(32)
    root.flush(() => root.render(chain.element))
    root.flush(chain.update)
    expect(textContent(container)).toBe('1')
    expect(chain.renders).toBe(2)
    expect(container.commits).toBe(4)
    const keyed = (keys: readonly number[]) => (
      <ul>
        {keys.map((key) => (
          <li key={key}>{key}</li>
        ))}
      </ul>
    )
    root.flush(() => root.render(keyed([0, 1, 2, 3])))
    const retained = container.children[0]?.children[1]
    root.flush(() => root.render(keyed([2, 4, 1, 5])))
    expect(textContent(container)).toBe('2415')
    expect(container.children[0]?.children[2]).toBe(retained)
    const sparse = sparseCounter(8)
    root.flush(() => root.render(sparse.element))
    const sibling = container.children[0]?.children[7]
    root.flush(sparse.update)
    expect(textContent(container)).toBe('01231567')
    expect(container.children[0]?.children[7]).toBe(sibling)
    expect(sparse.renders).toBe(2)
    root.flush(() => root.render(<section>before</section>))
    const section = container.children[0]
    root.flush(() => root.render(<section>{chain.element}</section>))
    root.flush(chain.update)
    expect(container.children[0]).toBe(section)
    expect(textContent(container)).toBe('1')
    root.flush(() => root.render(null))
    expect(container.children).toEqual([])
  })

  test(`${renderer} matches React on keyed head insert/remove, nested fragments, memo bailouts, and DirectText swaps`, () => {
    const container = memoryContainer()
    const root = createRoot(container)
    const MemoRow = memo(function MemoRow({ id, extra }: { id: number; extra?: string }) {
      if (id % 5 === 0) return null
      if (id % 3 === 0) {
        return (
          <>
            <span>{`a${id}`}</span>
            {extra ? <span>{extra}</span> : null}
            <span>{`b${id}`}</span>
          </>
        )
      }
      return <span>{`r${id}`}</span>
    })
    const list = (ids: number[], extraFor?: number) => (
      <div>
        {ids.map((id) =>
          id % 4 === 1 ? (
            <span key={id}>{`h${id}`}</span>
          ) : (
            <MemoRow key={id} id={id} extra={extraFor === id ? `x${id}` : undefined} />
          ),
        )}
      </div>
    )
    const expectedText = (ids: number[], extraFor?: number) =>
      ids
        .map((id) => {
          if (id % 4 === 1) return `h${id}`
          if (id % 5 === 0) return ''
          if (id % 3 === 0) return `a${id}${extraFor === id ? `x${id}` : ''}b${id}`
          return `r${id}`
        })
        .join('')

    // head insert, head remove, full reversal, and nested update alongside parent reorder
    let ids = [1, 2, 3, 4, 5, 6, 7, 8]
    root.flush(() => root.render(list(ids)))
    expect(textContent(container)).toBe(expectedText(ids))
    const byText = () =>
      new Map(container.children[0]!.children.map((node) => [textContent(node), node]))
    let prevNodes = byText()

    const steps: Array<[number[], number | undefined]> = [
      [[10, 11, 12, ...ids], undefined], // head insert
      [ids, undefined], // head remove
      [[...ids].reverse(), 6], // full reversal + nested fragment insert while parent reorders
      [[6, 3, 1, 2, 4, 5, 7, 8], 3], // move fragments + swap nested extra across double-buffered alternates
      [[7, 8, 9, 10, 1, 2], undefined], // mixed delete + insert + reorder with bailed-out MemoRows
      [[1, 2, 3, 4, 5, 6, 7, 8, 9], 9],
    ]
    let seed = 1337
    const nextRand = () => {
      seed = (seed * 1664525 + 1013904223) >>> 0
      return seed
    }
    for (let round = 0; round < 40; round++) {
      const pool = Array.from({ length: 18 }, (_, i) => i + 1)
      const next: number[] = []
      const count = nextRand() % 14
      for (let i = 0; i < count; i++) {
        const pick = nextRand() % pool.length
        next.push(pool.splice(pick, 1)[0]!)
      }
      steps.push([next, round % 2 === 0 ? next[0] : undefined])
    }

    for (const [nextIds, extraFor] of steps) {
      root.flush(() => root.render(list(nextIds, extraFor)))
      expect(textContent(container)).toBe(expectedText(nextIds, extraFor))
      const curNodes = byText()
      for (const [label, node] of curNodes) {
        if (prevNodes.has(label) && !label.startsWith('x')) {
          expect(node).toBe(prevNodes.get(label))
        }
      }
      prevNodes = curNodes
    }

    // DirectText <-> Host children round-trips
    root.flush(() => root.render(<div>plain</div>))
    expect(textContent(container)).toBe('plain')
    root.flush(() =>
      root.render(
        <div>
          <span>one</span>
          <span>two</span>
        </div>,
      ),
    )
    expect(textContent(container)).toBe('onetwo')
    root.flush(() => root.render(<div>back</div>))
    expect(textContent(container)).toBe('back')
    root.flush(() => root.render(<div>{null}</div>))
    expect(textContent(container)).toBe('')
    root.flush(() => root.render(null))
    expect(container.children).toEqual([])
  })

  test(`${renderer} runs insertion, layout and passive effects in commit order`, () => {
    const container = memoryContainer()
    const root = createRoot(container)
    const log: string[] = []
    function Test({ value }: { value: string }) {
      useInsertionEffect(() => {
        log.push('insert ' + value)
        return () => {
          log.push('remove ' + value)
        }
      }, [value])
      useLayoutEffect(() => {
        log.push('layout ' + textContent(container))
        return () => {
          log.push('unlayout ' + value)
        }
      }, [value])
      useEffect(() => {
        log.push('passive ' + value)
        return () => {
          log.push('unpassive ' + value)
        }
      }, [value])
      return <div>{value}</div>
    }
    root.flush(() => root.render(<Test value="a" />))
    root.flushEffects()
    expect(log.splice(0)).toEqual(['insert a', 'layout a', 'passive a'])
    root.flush(() => root.render(<Test value="b" />))
    root.flushEffects()
    expect(log).toEqual([
      'remove a',
      'insert b',
      'unlayout a',
      'layout b',
      'unpassive a',
      'passive b',
    ])
    root.flush(() => root.render(null))
    root.flushEffects()
  })

  test(`${renderer} finishes passive effects before rendering their synchronous updates`, async () => {
    const root = createRoot(memoryContainer())
    const events: string[] = []
    function Scene() {
      const [value, setValue] = useState(0)
      useEffect(() => {
        root.flush(() => setValue(1))
        return () => {
          events.push('unmount')
        }
      }, [])
      useEffect(() => {
        events.push('setup ' + value)
        return () => {
          events.push('cleanup ' + value)
        }
      }, [value])
      return null
    }
    root.flush(() => root.render(<Scene />))
    root.flushEffects()
    await Promise.resolve()
    root.flushEffects()
    root.flush(() => root.render(null))
    root.flushEffects()
    expect(events).toEqual(['setup 0', 'cleanup 0', 'setup 1', 'unmount', 'cleanup 1'])
  })

  test(`${renderer} settles effects that set equal state through unstable dependencies`, async () => {
    const container = memoryContainer()
    const root = createRoot(container)
    let renders = 0
    function Test() {
      const [value, setValue] = useState(0)
      const [, dispatch] = useReducer((state: number, _action: null) => state, 0)
      renders++
      const reset = () => setValue(0)
      const touch = () => dispatch(null)
      useEffect(() => {
        reset()
        touch()
      }, [reset, touch])
      return <div>{value}</div>
    }
    root.flush(() => root.render(<Test />))
    for (let turn = 0; turn < 10; turn++) await new Promise((done) => setTimeout(done, 0))
    expect(renders).toBe(2)
    expect(textContent(container)).toBe('0')
    root.flush(() => root.render(null))
  })

  test(`${renderer} stops a layout effect that updates on every commit`, async () => {
    const container = memoryContainer()
    const root = createRoot(container)
    let renders = 0
    class Boundary extends Component<{ children: ReactNode }, { failed: boolean }> {
      state = { failed: false }
      static getDerivedStateFromError() {
        return { failed: true }
      }
      render() {
        return this.state.failed ? <span>stopped</span> : this.props.children
      }
    }
    function Loop() {
      const [count, setCount] = useState(0)
      renders++
      useLayoutEffect(() => setCount(count + 1))
      return <div>{count}</div>
    }
    root.flush(() =>
      root.render(
        <Boundary>
          <Loop />
        </Boundary>,
      ),
    )
    for (let turn = 0; turn < 10; turn++) await new Promise((done) => setTimeout(done, 0))
    expect(textContent(container)).toBe('stopped')
    expect(renders).toBeGreaterThan(50)
    expect(renders).toBeLessThan(60)
    root.flush(() => root.render(null))
  })

  test(`${renderer} keeps a store update from child layout cleanup`, () => {
    const container = memoryContainer()
    const root = createRoot(container)
    const listeners = new Set<() => void>()
    let snapshot = 0
    let setChild = (_value: number) => {}
    const subscribe = (listener: () => void) => {
      listeners.add(listener)
      return () => {
        listeners.delete(listener)
      }
    }
    function Child() {
      const [value, set] = useState(0)
      setChild = set
      useLayoutEffect(
        () => () => {
          snapshot = 1
          for (const listener of listeners) listener()
        },
        [value],
      )
      return <i>{value}</i>
    }
    const Reader = memo(function Reader() {
      const value = useSyncExternalStore(subscribe, () => snapshot)
      return (
        <>
          <span>{value}</span>
          <Child />
        </>
      )
    })
    root.flush(() => root.render(<Reader />))
    root.flushEffects()
    root.flush(() => setChild(1))
    expect(textContent(container)).toBe('11')
    root.flush(() => root.render(null))
  })

  test(`${renderer} preserves hook identity, reads context, and updates a portal`, () => {
    const container = memoryContainer()
    const target = memoryContainer()
    const root = createRoot(container)
    const handle = createRef<{ read(): string }>()
    const context = createContext('default')
    let snapshot = 0
    let notify = () => {}
    let subscriptions = 0
    let cleanups = 0
    const subscribe = (listener: () => void) => {
      subscriptions++
      notify = listener
      return () => {
        cleanups++
        notify = () => {}
      }
    }
    let runs = 0
    let computations = 0
    let id = ''
    let callback = () => {}
    let update = (_change: number) => {}
    const Value = memo(
      forwardRef<{ read(): string }, { seed: number }>(function Value({ seed }, ref) {
        runs++
        const string = useContext(context) + use(context)
        const [count, dispatch] = useReducer(
          (state: number, change: number) => state + change,
          seed,
          (value) => value * 2,
        )
        update = dispatch
        const store = useSyncExternalStore(subscribe, () => snapshot)
        const saved = useRef({ id: '' })
        const ownId = useId()
        if (!id) id = ownId
        expect(ownId).toBe(id)
        const call = useCallback(() => {}, [])
        if (runs === 1) callback = call
        expect(call).toBe(callback)
        const memoValue = useMemo(() => {
          computations++
          return string + ':' + count + ':' + store
        }, [string, count, store])
        useImperativeHandle(ref, () => ({ read: () => memoValue }), [memoValue])
        useLayoutEffect(() => {
          saved.current.id = ownId
        }, [saved, ownId])
        const cache = compilerCache(2)
        if (cache[0] !== memoValue) {
          cache[0] = memoValue
          cache[1] = <output>{memoValue}</output>
        }
        const element = cache[1]
        if (!isValidElement(element)) throw new Error('Invalid cached element')
        return element
      }),
    )
    const tree = (value: string) => (
      <context.Provider value={value}>
        {root.portal(<Value seed={2} ref={handle} />, target)}
      </context.Provider>
    )
    root.flush(() => root.render(tree('a')))
    root.flushEffects()
    expect(textContent(target)).toBe('aa:4:0')
    root.flush(() => root.render(tree('a')))
    expect(runs).toBe(1)
    root.flush(() => update(3))
    root.flush(() => {
      snapshot = 5
      notify()
    })
    expect(handle.current?.read()).toBe('aa:7:5')
    root.flush(() => root.render(tree('b')))
    root.flushEffects()
    expect(textContent(target)).toBe('bb:7:5')
    expect(computations).toBe(4)
    expect(subscriptions).toBe(1)
    expect(cleanups).toBe(0)
    root.flush(() => root.render(null))
    root.flushEffects()
    expect(handle.current).toBeNull()
    expect(target.children).toEqual([])
    expect(cleanups).toBe(1)
  })

  test(`${renderer} ignores extra arguments passed to useState and useReducer dispatchers`, () => {
    const container = memoryContainer()
    const root = createRoot(container)
    let setText: ((next: string) => void) | undefined
    let dispatchCount: ((delta: number) => void) | undefined
    function Form() {
      const [text, set] = useState('')
      const [count, dispatch] = useReducer((n: number, delta: number) => n + delta, 0)
      setText = set
      dispatchCount = dispatch
      return <span>{`${text}:${count}`}</span>
    }
    root.flush(() => root.render(<Form />))
    expect(textContent(container)).toBe(':0')
    root.flush(() => {
      // multi-arg callbacks like onValueChange(next, details) pass an object as the 2nd arg
      if (setText)
        Reflect.apply(setText, undefined, [
          'Core Team',
          { reason: 'input', canceled: false },
        ])
      if (dispatchCount)
        Reflect.apply(dispatchCount, undefined, [2, { reason: 'increment' }])
    })
    expect(textContent(container)).toBe('Core Team:2')
    root.flush(() => root.render(null))
  })

  test(`${renderer} shows a Suspense fallback and catches a descendant error`, async () => {
    const container = memoryContainer()
    const root = createRoot(container)
    const content = Promise.withResolvers<string>()
    const module = Promise.withResolvers<{ default: () => ReactNode }>()
    const Lazy = lazy(() => module.promise)
    function ComponentUsingPromise() {
      return <span>{use(content.promise)}</span>
    }
    const tree = () => (
      <Suspense fallback={<em>waiting</em>}>
        <Lazy />
        <ComponentUsingPromise />
      </Suspense>
    )
    root.flush(() => root.render(tree()))
    expect(textContent(container)).toBe('waiting')
    const reveal = Promise.withResolvers<void>()
    container.notify = () => {
      if (textContent(container) === 'lazy:data') reveal.resolve()
    }
    content.resolve('data')
    module.resolve({ default: () => <span>lazy:</span> })
    await reveal.promise
    container.notify = null
    expect(textContent(container)).toBe('lazy:data')

    const caught: unknown[] = []
    const failure = new Error('render failure')
    class Boundary extends Component<{ children: ReactNode }, { failed: boolean }> {
      state = { failed: false }
      static getDerivedStateFromError() {
        return { failed: true }
      }
      componentDidCatch(error: Error) {
        caught.push(error)
      }
      render() {
        return this.state.failed ? <span>recovered</span> : this.props.children
      }
    }
    let fail = () => {}
    function Broken() {
      const [broken, set] = useState(false)
      fail = () => set(true)
      if (broken) throw failure
      return <span>intact</span>
    }
    root.flush(() =>
      root.render(
        <Boundary>
          <Broken />
        </Boundary>,
      ),
    )
    expect(textContent(container)).toBe('intact')
    root.flush(fail)
    expect(textContent(container)).toBe('recovered')
    expect(caught).toEqual([failure])

    const layoutFailure = new Error('layout effect failure')
    function BrokenLayout() {
      useLayoutEffect(() => {
        throw layoutFailure
      }, [])
      return <span>before layout</span>
    }
    root.flush(() =>
      root.render(
        <Boundary key="layout">
          <BrokenLayout />
        </Boundary>,
      ),
    )
    expect(textContent(container)).toBe('recovered')
    expect(caught).toEqual([failure, layoutFailure])

    const refFailure = new Error('ref attachment failure')
    const refCalls: boolean[] = []
    root.flush(() =>
      root.render(
        <Boundary key="ref">
          <span
            ref={(node) => {
              refCalls.push(node !== null)
              if (node !== null) throw refFailure
            }}
          >
            before ref
          </span>
        </Boundary>,
      ),
    )
    expect(textContent(container)).toBe('recovered')
    expect(caught).toEqual([failure, layoutFailure, refFailure])
    expect(refCalls).toEqual([true, false])

    let transition = (_action: () => void | Promise<void>) => {}
    function BrokenTransition() {
      const [pending, start] = useTransition()
      transition = start
      return <span>{pending ? 'pending' : 'intact'}</span>
    }
    for (const asynchronous of [false, true]) {
      const transitionFailure = new Error('transition action failure')
      const action = Promise.withResolvers<void>()
      root.flush(() =>
        root.render(
          <Boundary key={String(asynchronous)}>
            <BrokenTransition />
          </Boundary>,
        ),
      )
      expect(textContent(container)).toBe('intact')
      const recovered = Promise.withResolvers<void>()
      container.notify = () => {
        if (textContent(container) === 'recovered') recovered.resolve()
      }
      if (asynchronous) {
        root.flush(() => transition(() => action.promise))
        expect(textContent(container)).toBe('pending')
        action.reject(transitionFailure)
      } else
        root.flush(() =>
          transition(() => {
            throw transitionFailure
          }),
        )
      await recovered.promise
      container.notify = null
      expect(caught.at(-1)).toBe(transitionFailure)
    }
    root.flush(() => root.render(null))
  })

  test(`${renderer} passes the pre-mutation snapshot to a class update`, () => {
    const container = memoryContainer()
    const root = createRoot(container)
    const updates: Array<[string, string, string]> = []

    class Snapshot extends Component<{ value: string }, object, string> {
      getSnapshotBeforeUpdate() {
        return textContent(container)
      }

      componentDidUpdate(
        previous: Readonly<{ value: string }>,
        _state: object,
        snapshot?: string,
      ) {
        updates.push([previous.value, snapshot ?? '', textContent(container)])
      }

      render() {
        return <span>{this.props.value}</span>
      }
    }

    root.flush(() => root.render(<Snapshot value="before" />))
    root.flush(() => root.render(<Snapshot value="after" />))
    expect(updates).toEqual([['before', 'before', 'after']])
    root.flush(() => root.render(null))
  })

  test(`${renderer} preserves Activity state and reconnects layout effects`, () => {
    const container = memoryContainer()
    const root = createRoot(container)
    const log: string[] = []
    const lifecycle: string[] = []
    let update = (_value: number) => {}
    function Counter() {
      const [count, set] = useState(0)
      update = set
      useLayoutEffect(() => {
        log.push('connect')
        return () => {
          log.push('disconnect')
        }
      }, [])
      return (
        <div>
          <span>{count}</span>
        </div>
      )
    }
    class VisibleCounter extends Component {
      componentDidMount() {
        lifecycle.push('mount')
      }
      componentWillUnmount() {
        lifecycle.push('unmount')
      }
      render() {
        return <Counter />
      }
    }
    const counter = <VisibleCounter />
    const tree = (mode: 'hidden' | 'visible') => (
      <Activity mode={mode}>{counter}</Activity>
    )
    root.flush(() => root.render(tree('visible')))
    const instance = container.children[0]
    root.flush(() => update(8))
    root.flush(() => root.render(tree('hidden')))
    expect(textContent(container)).toBe('')
    expect(instance?.hidden).toBe(true)
    expect(instance?.children[0]?.hidden).toBe(false)
    expect(log).toEqual(['connect', 'disconnect'])
    expect(lifecycle).toEqual(['mount', 'unmount'])
    root.flush(() => root.render(tree('visible')))
    expect(textContent(container)).toBe('8')
    expect(container.children[0]).toBe(instance)
    expect(log).toEqual(['connect', 'disconnect', 'connect'])
    expect(lifecycle).toEqual(['mount', 'unmount', 'mount'])
    root.flush(() => root.render(null))
  })

  test(`${renderer} reaches context readers below memoized subtrees`, async () => {
    const settle = async () => {
      for (let turn = 0; turn < 10; turn++)
        await new Promise((done) => setTimeout(done, 0))
    }
    const container = memoryContainer()
    const root = createRoot(container)
    const outer = createContext('o0')
    const inner = createContext('i0')
    let staticRenders = 0
    let startReading = () => {}
    function Reader() {
      return <b>{useContext(outer) + useContext(inner)}</b>
    }
    function Late() {
      const [reading, setReading] = useState(false)
      startReading = () => setReading(true)
      return <i>{reading ? use(outer) : '-'}</i>
    }
    const Static = memo(function Static() {
      staticRenders++
      return (
        <div>
          <Reader />
          <Late />
          <outer.Consumer>{(value) => <u>{value}</u>}</outer.Consumer>
          <outer.Provider value="s">
            <Reader />
          </outer.Provider>
        </div>
      )
    })
    const tree = (o: string, i: string, mode: 'hidden' | 'visible') => (
      <outer.Provider value={o}>
        <inner.Provider value={i}>
          <Static />
          <Activity mode={mode}>
            <Static />
          </Activity>
        </inner.Provider>
      </outer.Provider>
    )
    root.flush(() => root.render(tree('o0', 'i0', 'visible')))
    expect(textContent(container)).toBe('o0i0-o0si0'.repeat(2))
    root.flush(() => root.render(tree('o1', 'i0', 'hidden')))
    expect(textContent(container)).toBe('o1i0-o1si0')
    root.flush(() => root.render(tree('o1', 'i1', 'hidden')))
    expect(textContent(container)).toBe('o1i1-o1si1')
    root.flush(startReading)
    root.flush(() => root.render(tree('o1', 'i1', 'visible')))
    await settle()
    expect(textContent(container)).toBe('o1i1-o1si1o1i1o1o1si1')
    root.flush(() => startTransition(() => root.render(tree('o2', 'i1', 'visible'))))
    await settle()
    expect(textContent(container)).toBe('o2i1-o2si1o2i1o2o2si1')
    expect(staticRenders).toBe(2)
    root.flush(() => root.render(null))
  })

  test(`${renderer} keeps actions pending and reverts optimistic state when they settle`, async () => {
    const container = memoryContainer()
    const root = createRoot(container)
    const reply = Promise.withResolvers<number>()
    let send = () => {}
    function Editor() {
      const [value, action, acting] = useActionState(
        async (before: number, amount: number) => before + amount + (await reply.promise),
        2,
      )
      const [optimistic, setOptimistic] = useOptimistic(
        value,
        (current, amount: number) => current + amount,
      )
      const [pending, start] = useTransition()
      const deferred = useDeferredValue(value, 0)
      send = () =>
        start(() => {
          setOptimistic(3)
          action(3)
        })
      return (
        <p>{`${optimistic}:${pending || acting ? 'pending' : 'settled'}:${deferred}`}</p>
      )
    }
    root.flush(() => root.render(<Editor />))
    expect(textContent(container)).toBe('2:settled:0')
    root.flush(send)
    expect(textContent(container)).toContain('5:pending:')
    const complete = new Promise<void>((resolve) => {
      container.notify = () => {
        if (textContent(container) === '9:settled:9') resolve()
      }
    })
    reply.resolve(4)
    await complete
    container.notify = null
    expect(textContent(container)).toBe('9:settled:9')
    root.flush(() => root.render(null))
  })

  test(`${renderer} keeps external-store reads consistent when interrupting an explicit transition`, async () => {
    const container = memoryContainer()
    const root = createRoot(container)
    let snapshot = 1
    const listeners = new Set<() => void>()
    const subscribe = (listener: () => void) => {
      listeners.add(listener)
      return () => {
        listeners.delete(listener)
      }
    }
    const notify = () => {
      for (const listener of listeners) listener()
    }
    let start = () => {}
    let mutateOnRender = false
    const commits: string[] = []
    function Store() {
      return <span>{useSyncExternalStore(subscribe, () => snapshot)}</span>
    }
    function Mutator({ phase }: { phase: string }) {
      if (phase === 'next' && mutateOnRender) {
        mutateOnRender = false
        snapshot = 2
      }
      return <em>{phase}</em>
    }
    function Scene() {
      const [phase, setPhase] = useState('initial')
      start = () => startTransition(() => setPhase('next'))
      return (
        <main>
          <Store />
          <Mutator phase={phase} />
          <Store />
        </main>
      )
    }

    root.flush(() => root.render(<Scene />))
    root.flushEffects()
    expect(textContent(container)).toBe('1initial1')

    const settled = Promise.withResolvers<void>()
    container.notify = () => {
      const text = textContent(container)
      commits.push(text)
      if (text === '2next2') settled.resolve()
    }
    mutateOnRender = true
    start()
    await settled.promise
    container.notify = null
    for (const committed of commits) expect(committed[0]).toBe(committed.at(-1))
    expect(textContent(container)).toBe('2next2')

    const notified = Promise.withResolvers<void>()
    container.notify = () => {
      const text = textContent(container)
      commits.push(text)
      if (text === '3next3') notified.resolve()
    }
    startTransition(() => {
      snapshot = 3
      notify()
    })
    await notified.promise
    container.notify = null
    for (const committed of commits) expect(committed[0]).toBe(committed.at(-1))
    expect(textContent(container)).toBe('3next3')
    root.flush(() => root.render(null))
    root.flushEffects()
  })
}

test('One yields mid-transition, commits urgent input, and replays in update order', () => {
  const container = memoryContainer()
  const slices: Work[] = []
  let budget = 0
  const root = createOneRoot(container, {
    schedule(work) {
      slices.push(work)
      return () => {
        const index = slices.indexOf(work)
        if (index !== -1) slices.splice(index, 1)
      }
    },
    shouldYield: () => budget-- <= 0,
  })

  let set = (_update: (value: number) => number) => {}
  const rendered: number[] = []
  let renderCache: unknown[] = []
  function Scene() {
    const [value, update] = useState(1)
    const cache = compilerCache(2)
    if (cache[0] !== value) {
      cache[0] = value
      cache[1] = <h1>{value}</h1>
    }
    set = update
    rendered.push(value)
    renderCache = cache
    const heading = cache[1]
    if (!isValidElement(heading)) throw new Error('Missing cached heading')
    return (
      <main>
        {heading}
        {list(40)}
      </main>
    )
  }

  root.flush(() => root.render(<Scene />))
  const heading = container.children[0]!.children[0]!
  const commits = container.commits
  const committedCache = renderCache
  startTransition(() => set((value) => value + 10))
  budget = 10
  const remaining = slices.shift()!(false)
  expect(remaining).toBeFunction()
  expect(rendered).toEqual([1, 11])
  expect(committedCache[0]).toBe(1)
  expect(textContent(heading)).toBe('1')
  expect(container.commits).toBe(commits)

  root.flush(() => set((value) => value * 2))
  expect(textContent(heading)).toBe('2')
  expect(container.commits).toBe(commits + 1)
  remaining?.(true)
  expect(textContent(heading)).toBe('22')
  expect(container.commits).toBe(commits + 2)
  expect(rendered).toEqual([1, 11, 2, 22])
  root.flush(() => root.render(null))
})

test('rolling telemetry with the dev menu closed traces no renders', () => {
  const container = memoryContainer()
  const traced = { commits: 0, interactionReads: 0 }
  const renderer = createRenderer(memoryHost, {
    scheduler: { schedule: () => () => {}, shouldYield: () => false },
    diagnostics: {
      active: renderDiagnosticsActive,
      interactionActive() {
        traced.interactionReads++
        return false
      },
      commit() {
        traced.commits++
      },
    },
  })
  const root = renderer.createRoot(container)
  let increment = () => {}
  function Counter() {
    const [count, setCount] = useState(0)
    increment = () => setCount((value) => value + 1)
    return <output>{count}</output>
  }

  globalThis.__oneProfilerActive = 'telemetry'
  try {
    renderer.flushSync(() => root.render(<Counter />))
    increment()
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('1')
    expect(traced).toEqual({ commits: 0, interactionReads: 0 })

    globalThis.__oneProfilerActive = true
    increment()
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('2')
    expect(traced).toEqual({ commits: 1, interactionReads: 1 })
  } finally {
    globalThis.__oneProfilerActive = undefined
  }
})

test('One abandons detached host preparation when urgent input commits', () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const oldRaf = globalThis.requestAnimationFrame
  let time = 0
  const clock = spyOn(performance, 'now').mockImplementation(() => time)
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const container = memoryContainer()
    const prepared: unknown[] = []
    const discarded: unknown[] = []
    const attached: unknown[] = []
    let interrupt = true
    const renderer = createRenderer(
      {
        ...memoryHost,
        prepareInitialInstance: memoryHost.createInstance,
        prepareDetachedTree(instance) {
          return {
            *prepare(): HostPreparation {
              prepared.push(instance)
              if (interrupt) time++
              yield 'native'
            },
            discard() {
              discarded.push(instance)
            },
          }
        },
      },
      {
        scheduler: {
          schedule(task) {
            work.push(task)
            return () => {}
          },
          shouldYield: () => interrupt && prepared.length > 0,
        },
      },
    )
    const root = renderer.createRoot(container)
    let setRows = (_value: boolean) => {}
    let setTitle = (_value: string) => {}
    let setVisible = (_value: boolean) => {}
    function Screen() {
      const [rows, updateRows] = useState(false)
      const [title, updateTitle] = useState('ready')
      const [visible, updateVisible] = useState(false)
      setRows = updateRows
      setTitle = updateTitle
      setVisible = updateVisible
      return (
        <main>
          <h1>{title}</h1>
          {rows && (
            <Activity mode={visible ? 'visible' : 'hidden'}>
              <section
                ref={(node) => {
                  if (node) attached.push(node)
                }}
              >
                <span>first</span>
                <span>last</span>
              </section>
            </Activity>
          )}
        </main>
      )
    }
    renderer.flushSync(() => root.render(<Screen />))
    startTransition(() => setRows(true))
    expect(work.shift()!(false)).toBeUndefined()
    expect(frames).toHaveLength(1)
    expect(prepared).toHaveLength(1)
    expect(textContent(container)).toBe('ready')
    expect(attached).toHaveLength(0)

    renderer.flushSync(() => setTitle('input'))
    expect(textContent(container)).toBe('input')
    expect(attached).toHaveLength(0)
    expect(discarded).toEqual([prepared[0]])

    interrupt = false
    frames.shift()!(0)
    expect(work.shift()!(true)).toBeUndefined()
    expect(prepared).toHaveLength(2)
    expect(container.children[0]?.children[1]).toBeUndefined()
    expect(frames).toHaveLength(1)
    let task = work.shift()
    while (task || frames.length) {
      if (!task) frames.shift()!(0)
      task = (task?.(true) || work.shift()) ?? undefined
    }
    expect(textContent(container)).toBe('input')
    expect(attached).toHaveLength(0)
    expect(container.children[0]?.children[1]).toBe(prepared[1])

    renderer.flushSync(() => setVisible(true))
    expect(textContent(container)).toBe('inputfirstlast')
    expect(attached).toEqual([prepared[1]])
  } finally {
    clock.mockRestore()
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One discards a visible transition before publishing stale hosts', () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const clock = spyOn(performance, 'now').mockReturnValue(0)
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const container = memoryContainer()
    const prepared: unknown[] = []
    const discarded: unknown[] = []
    const attached: unknown[] = []
    const renderer = createRenderer(
      {
        ...memoryHost,
        prepareInitialInstance: memoryHost.createInstance,
        prepareDetachedTree(instance, _parent, kind) {
          expect(kind).toBe('transition')
          return {
            *prepare(): HostPreparation {
              prepared.push(instance)
              yield 'native'
            },
            discard() {
              discarded.push(instance)
            },
          }
        },
      },
      {
        scheduler: {
          schedule(task) {
            work.push(task)
            return () => {}
          },
          shouldYield: () => prepared.length > 0 && !discarded.length,
        },
      },
    )
    const root = renderer.createRoot(container)
    let setRows = (_value: boolean) => {}
    let setTitle = (_value: string) => {}
    function Screen() {
      const [rows, updateRows] = useState(false)
      const [title, updateTitle] = useState('ready')
      setRows = updateRows
      setTitle = updateTitle
      return (
        <main>
          <h1>{title}</h1>
          {rows && (
            <section
              ref={(node) => {
                if (node) attached.push(node)
              }}
            >
              first last
            </section>
          )}
        </main>
      )
    }

    renderer.flushSync(() => root.render(<Screen />))
    startTransition(() => setRows(true))
    let next = work.shift()!(false)
    expect(prepared).toHaveLength(1)
    expect(textContent(container)).toBe('ready')
    expect(attached).toHaveLength(0)

    renderer.flushSync(() => setTitle('input'))
    expect(textContent(container)).toBe('input')
    expect(discarded).toEqual([prepared[0]])
    expect(attached).toHaveLength(0)

    while (next || work.length || frames.length) {
      const task = next || work.shift()
      if (task) next = task(true)
      else frames.shift()!(0)
    }
    expect(prepared).toHaveLength(2)
    expect(textContent(container)).toBe('inputfirst last')
    expect(attached).toEqual([prepared[1]])
  } finally {
    clock.mockRestore()
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One discards a superseded speculative row before publishing it', () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const container = memoryContainer()
    const prepared: unknown[] = []
    const discarded: unknown[] = []
    let current = true
    const renderer = createRenderer(
      {
        ...memoryHost,
        prepareInitialInstance: memoryHost.createInstance,
        prepareDetachedTree(instance, parent, kind) {
          if (!current) return
          expect(kind).toBe('speculative-list-row')
          expect(parent).toBe(container.children[0])
          return {
            *prepare() {
              prepared.push(instance)
              current = false
              yield
            },
            isCurrent: () => current,
            discard() {
              discarded.push(instance)
            },
          }
        },
      },
      {
        scheduler: {
          schedule(task) {
            work.push(task)
            return () => {}
          },
          shouldYield: () => false,
        },
      },
    )
    const root = renderer.createRoot(container)
    let setRows = (_value: boolean) => {}
    function List() {
      const [rows, updateRows] = useState(false)
      setRows = updateRows
      return (
        <main>
          {rows && (
            <section>
              <span>row</span>
            </section>
          )}
        </main>
      )
    }
    renderer.flushSync(() => root.render(<List />))
    const commits = container.commits
    startListPreparation(() => setRows(true))
    for (let turn = 0; turn < 30 && (work.length || frames.length); turn++) {
      const task = work.shift()
      if (task) {
        const next = task(false)
        if (next) work.unshift(next)
      } else frames.shift()!(0)
    }
    expect(prepared).toHaveLength(1)
    expect(discarded).toEqual(prepared)
    expect(container.children[0]?.children[0]).not.toBe(prepared[0])
    expect(textContent(container)).toBe('row')
    expect(container.commits).toBe(commits + 1)
  } finally {
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One yields between pending passive effects before rendering a transition', () => {
  const container = memoryContainer()
  const slices: Work[] = []
  let outOfTime = true
  const root = createOneRoot(container, {
    schedule(work) {
      slices.push(work)
      return () => {
        const index = slices.indexOf(work)
        if (index !== -1) slices.splice(index, 1)
      }
    },
    shouldYield: () => outOfTime,
  })
  const effects: number[] = []
  function Row({ id }: { id: number }) {
    useEffect(() => {
      effects.push(id)
    }, [id])
    return null
  }
  function Scene() {
    const [label, setLabel] = useState('before')
    useLayoutEffect(() => {
      startTransition(() => setLabel('after'))
    }, [])
    return (
      <main>
        {label}
        <Row id={1} />
        <Row id={2} />
        <Row id={3} />
      </main>
    )
  }

  root.flush(() => root.render(<Scene />))
  expect(slices).toHaveLength(2)
  expect(effects).toEqual([])
  const second = slices.shift()!(false)
  expect(effects).toEqual([1])
  expect(textContent(container)).toBe('before')
  const third = second!(false)
  expect(effects).toEqual([1, 2])
  expect(textContent(container)).toBe('before')
  outOfTime = false
  third!(false)
  expect(effects).toEqual([1, 2, 3])
  expect(textContent(container)).toBe('after')
  expect(slices).toHaveLength(0)
  root.flush(() => root.render(null))
})

// each host gives a turn its first milliseconds, and counts how often it is asked for the time
const clocks = {
  native(time: () => number) {
    type Turn = (timedOut: boolean, milliseconds: number) => Turn | void
    const turns: Turn[] = []
    let asks = 0
    let ends = 0
    spyOn(performance, 'now').mockImplementation(time)
    const scheduler = runtimeScheduler({
      unstable_NormalPriority: 3,
      unstable_scheduleCallback: (_priority: number, turn: Turn) => {
        turns.push(turn)
        return {}
      },
      unstable_cancelCallback() {},
      unstable_shouldYield() {
        asks++
        return time() >= ends
      },
    })
    return {
      scheduler,
      milliseconds: 2,
      asks: () => asks,
      turn() {
        ends = time() + 2
        const rest = turns.shift()!(false, 2)
        if (rest) turns.unshift(rest)
      },
      pending: () => turns.length > 0,
    }
  },
  browser(time: () => number) {
    let asks = 0
    const turns: (() => void)[] = []
    spyOn(performance, 'now').mockImplementation(() => {
      asks++
      return time()
    })
    return {
      scheduler: runtimeScheduler(null, (flush) => turns.push(flush)),
      milliseconds: 5,
      asks: () => asks,
      turn: () => turns.shift()!(),
      pending: () => turns.length > 0,
    }
  },
}

for (const [host, clock] of Object.entries(clocks)) {
  test(`One ends a turn at the first component or effect past its time on a ${host} host`, () => {
    let time = 0
    const { scheduler, milliseconds, turn, pending } = clock(() => time)
    const root = createOneRoot(memoryContainer(), scheduler)
    const cost = 0.5
    function Row({ round }: { round: number }) {
      time += cost
      useEffect(() => {
        time += cost
      }, [round])
      return null
    }
    let advance = () => {}
    function Scene() {
      const [round, setRound] = useState(0)
      advance = () => setRound(round + 1)
      return Array.from({ length: 40 }, (_, key) => <Row key={key} round={round} />)
    }
    const longest = () => {
      let turns = 0
      let most = 0
      while (pending()) {
        const start = time
        turn()
        turns++
        most = Math.max(most, time - start)
      }
      expect(turns).toBeGreaterThan(2)
      return most
    }
    try {
      root.flush(() => root.render(<Scene />))
      expect(longest()).toBeLessThan(milliseconds + cost)
      startTransition(advance)
      expect(longest()).toBeLessThan(milliseconds + cost)
    } finally {
      mock.restore()
    }
  })

  test(`One's own work shares its asks for the time on a ${host} host`, () => {
    const { scheduler, asks, turn, pending } = clock(() => 0)
    const root = createOneRoot(memoryContainer(), scheduler)
    try {
      root.flush(() => root.render(null))
      startTransition(() => root.render(list(800)))
      const before = asks()
      while (pending()) turn()
      expect(asks() - before).toBeLessThan(800)
    } finally {
      mock.restore()
    }
  })
}

test('One asks a native host after a component only once its turn is over', () => {
  let time = 0
  const { scheduler, asks, turn, pending } = clocks.native(() => time)
  const root = createOneRoot(memoryContainer(), scheduler)
  function Row() {
    time += 0.1
    return null
  }
  try {
    root.flush(() => root.render(null))
    startTransition(() =>
      root.render(Array.from({ length: 800 }, (_, key) => <Row key={key} />)),
    )
    const before = asks()
    while (pending()) turn()
    expect(asks() - before).toBeLessThan(400)
  } finally {
    mock.restore()
  }
})

test('One restarts a pass when a child render changes an external store', () => {
  const container = memoryContainer()
  const root = createOneRoot(container)
  const listeners = new Set<() => void>()
  let snapshot = 0
  let setChild = (_value: number) => {}
  const subscribe = (listener: () => void) => {
    listeners.add(listener)
    return () => {
      listeners.delete(listener)
    }
  }
  function Child() {
    const [value, set] = useState(0)
    setChild = set
    if (value === 1 && snapshot === 0) {
      snapshot = 1
      for (const listener of listeners) listener()
    }
    return <i>{value}</i>
  }
  const Reader = memo(function Reader() {
    const value = useSyncExternalStore(subscribe, () => snapshot)
    return (
      <>
        <span>{value}</span>
        <Child />
      </>
    )
  })
  root.flush(() => root.render(<Reader />))
  root.flushEffects()
  root.flush(() => setChild(1))
  expect(textContent(container)).toBe('11')
  root.flush(() => root.render(null))
})

test('One batches live store writes on the concurrent root without tearing', () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  let budget = Infinity
  try {
    const renderer = createRenderer(memoryHost, {
      concurrentStoreUpdates: true,
      scheduler: {
        schedule(task) {
          work.push(task)
          return () => {
            const index = work.indexOf(task)
            if (index !== -1) work.splice(index, 1)
          }
        },
        shouldYield: () => budget-- <= 0,
      },
    })
    const container = memoryContainer()
    const root = renderer.createRoot(container)
    const commits: string[] = []
    container.notify = () => {
      commits.push(textContent(container))
    }
    let version = 0
    const listeners = new Set<() => void>()
    const subscribe = (listener: () => void) => {
      listeners.add(listener)
      return () => {
        listeners.delete(listener)
      }
    }
    const read = () => version
    function put(next: number) {
      version = next
      for (const listener of listeners) listener()
    }
    const Reader = memo(function Reader() {
      return <span>{useSyncExternalStore(subscribe, read)}</span>
    })
    const first = <Reader />
    let input = (_value: string) => {}
    let mount = (_value: boolean) => {}
    function Scene() {
      const [show, setShow] = useState(false)
      const [label, setLabel] = useState('initial')
      mount = setShow
      input = setLabel
      return (
        <section>
          {first}
          <em>{label}</em>
          {show ? <Reader /> : null}
        </section>
      )
    }
    renderer.flushSync(() => root.render(<Scene />))
    root.flushEffects()
    expect(textContent(container)).toBe('0initial')
    put(1)
    put(2)
    expect(frames.length).toBe(1)
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('0initial')
    frames.shift()!(0)
    budget = 4
    const remaining = work.shift()!(false)
    expect(remaining).toBeFunction()
    renderer.flushSync(() => input('input'))
    expect(textContent(container)).toBe('0input')
    remaining?.(true)
    expect(textContent(container)).toBe('2input')

    put(3)
    renderer.flushSync(() => mount(true))
    expect(commits).toEqual(['0initial', '0input', '2input', '3input3'])
  } finally {
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One commits a transition whose store changes on every yield', () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const renderer = createRenderer(
      {
        ...memoryHost,
        prepareInitialInstance: memoryHost.createInstance,
        prepareDetachedTree: () => ({
          *prepare(): HostPreparation {
            yield 'native'
          },
          discard() {},
        }),
      },
      {
        scheduler: {
          schedule(task) {
            work.push(task)
            return () => {
              const index = work.indexOf(task)
              if (index !== -1) work.splice(index, 1)
            }
          },
          shouldYield: () => false,
        },
      },
    )
    const container = memoryContainer()
    const root = renderer.createRoot(container)
    let version = 0
    const read = () => version
    const subscribe = () => () => {}
    function Reader() {
      return <span>{useSyncExternalStore(subscribe, read)}</span>
    }
    let open = () => {}
    function Scene() {
      const [show, setShow] = useState(false)
      open = () => startTransition(() => setShow(true))
      return <section>{show ? <Reader /> : 'closed'}</section>
    }
    renderer.flushSync(() => root.render(<Scene />))
    root.flushEffects()
    open()
    // a store that starts on its first read answers differently after every pause
    for (let turn = 0; turn < 40 && textContent(container) === 'closed'; turn++) {
      const rest = work.shift()?.(false)
      if (rest) work.unshift(rest)
      frames.shift()?.(turn * 16)
      version++
    }
    expect(textContent(container)).not.toBe('closed')
  } finally {
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One redraws a subscribed reader whose store changes while a stale transition reruns', () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const renderer = createRenderer(memoryHost, {
      concurrentStoreUpdates: true,
      scheduler: {
        schedule(task) {
          work.push(task)
          return () => {
            const index = work.indexOf(task)
            if (index !== -1) work.splice(index, 1)
          }
        },
        shouldYield: () => false,
      },
    })
    const container = memoryContainer()
    const root = renderer.createRoot(container)
    let todos = 0
    const listeners = new Set<() => void>()
    const subscribe = (listener: () => void) => {
      listeners.add(listener)
      return () => listeners.delete(listener)
    }
    const read = () => todos
    function List(_: { open: boolean }) {
      return <span>{useSyncExternalStore(subscribe, read)}</span>
    }
    // its first two renders leave the pass stale, the second also adds a todo
    let started = 0
    const readStarted = () => started
    function Starting() {
      const value = useSyncExternalStore(() => () => {}, readStarted)
      if (started < 2) {
        started++
        if (started === 2) {
          todos = 1
          for (const listener of listeners) listener()
        }
      }
      return <em>{value ? '' : ''}</em>
    }
    let open = () => {}
    function Scene() {
      const [show, setShow] = useState(false)
      open = () => startTransition(() => setShow(true))
      return (
        <section>
          <List open={show} />
          {show ? <Starting /> : null}
        </section>
      )
    }
    renderer.flushSync(() => root.render(<Scene />))
    root.flushEffects()
    expect(textContent(container)).toBe('0')
    open()
    for (let turn = 0; turn < 40; turn++) {
      const rest = work.shift()?.(false)
      if (rest) work.unshift(rest)
      root.flushEffects()
      frames.shift()?.(turn * 16)
    }
    expect(started).toBe(2)
    expect(textContent(container)).toBe('1')
  } finally {
    globalThis.requestAnimationFrame = oldRaf
  }
})

type TurnHost = 'native' | 'browser' | 'preparing'

// a page of cells on a host that gives react one turn a frame, which holds a third of
// twelve. its scheduler has a task it kept for 100 frames run whole
function pageInTurns(
  host: TurnHost = 'native',
  { traced = false, concurrentStoreUpdates = false } = {},
) {
  const frames: FrameRequestCallback[] = []
  const work: { run: Work; since: number }[] = []
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  let time = 0
  const clock = spyOn(performance, 'now').mockImplementation(() => time)
  let frame = 0
  let left = 0
  let rendered = 0
  const commits: string[] = []
  const renders: ComponentRender[] = []
  const failure = new Error('the host failed')
  const preparation = {
    prepareInitialInstance: memoryHost.createInstance,
    prepareDetachedTree: () => ({
      *prepare(): HostPreparation {
        yield 'native'
      },
      discard() {},
    }),
  }
  const renderer = createRenderer(
    { ...memoryHost, ...(host === 'preparing' ? preparation : {}) },
    {
      concurrentStoreUpdates,
      scheduler: {
        schedule(run) {
          const task = { run, since: frame }
          work.push(task)
          return () => {
            const index = work.indexOf(task)
            if (index !== -1) work.splice(index, 1)
          }
        },
        shouldYield: () => left-- <= 0,
      },
      diagnostics: {
        active: () => traced,
        interactionActive: () => false,
        commit: (_container, components) => void renders.push(...components),
      },
      onUncaughtError(error) {
        if (error !== failure) throw error
      },
    },
  )
  const container = memoryContainer()
  const commit = () => void commits.push(textContent(container).trim())
  const root = renderer.createRoot(
    container,
    null,
    host === 'browser' ? 'concurrent' : (render) => void requestAnimationFrame(render),
  )
  const Cell = memo(function Cell({ step }: { step: number | string }) {
    rendered++
    time += 3
    return <i>{`${step} `}</i>
  })
  const idle = () => !frames.length && !work.length
  // runs a frame with what changes in it, and tells how many cells react rendered
  function run(change?: () => void) {
    frame++
    time = frame * 16
    for (const callback of frames.splice(0)) callback(time)
    change?.()
    left = 25
    rendered = 0
    const task = work.shift()
    const rest = task?.run(frame - task.since >= 100)
    if (task && rest) work.unshift({ run: rest, since: task.since })
    return rendered
  }
  return {
    commits,
    renders,
    flushSync: renderer.flushSync,
    flushSyncWork: renderer.flushSyncWork,
    render: (page: ReactNode) => root.render(page),
    cells: (step: number | string, count = 12) =>
      Array.from({ length: count }, (_, key) => <Cell key={key} step={step} />),
    show(page: ReactNode) {
      renderer.flushSync(() => root.render(page))
      root.flushEffects()
      renders.length = 0
      container.notify = commit
    },
    failNextCommit() {
      container.notify = () => {
        container.notify = commit
        throw failure
      }
    },
    frame: run,
    // runs frames until nothing is left to do, and tells how many cells each rendered
    settle() {
      const turns: number[] = []
      while (!idle() && turns.length < 200) turns.push(run())
      expect(idle()).toBe(true)
      return turns
    },
    [Symbol.dispose]() {
      clock.mockRestore()
      globalThis.requestAnimationFrame = oldRaf
    },
  }
}

// a store whose readers see how often it changed
function countingStore() {
  let count = 0
  const listeners = new Set<() => void>()
  const subscribe = (listener: () => void) => {
    listeners.add(listener)
    return () => listeners.delete(listener)
  }
  return {
    change() {
      count++
      for (const listener of listeners) listener()
    },
    useCount: () => useSyncExternalStore(subscribe, () => count),
  }
}

const sum = (cells: readonly number[]) => cells.reduce((total, count) => total + count, 0)

// the step a commit shows in all of its cells
function stepOf(commit: string) {
  const [step, ...others] = new Set(commit.split(' '))
  expect(others).toEqual([])
  return Number(step)
}

const ways = {
  state: (set: () => void) => set(),
  'a transition': (set: () => void) => startTransition(set),
}

for (const [way, make] of Object.entries(ways)) {
  for (const host of ['native', 'browser'] as const)
    test(`One finishes a render that ${way} overtakes at every frame on a ${host} host`, () => {
      using page = pageInTurns(host)
      let show = (_step: number) => {}
      const Echo = memo(function Echo() {
        const [step, setStep] = useState(0)
        const last = show
        show = (next) => {
          last(next)
          setStep(next)
        }
        return page.cells(step, 1)
      })
      function Page() {
        const [step, setStep] = useState(0)
        show = setStep
        return (
          <section>
            {page.cells(step)}
            <Echo />
          </section>
        )
      }
      page.show(<Page />)
      const setSteps = show
      const turns: number[] = []
      for (let step = 1; step <= 60; step++)
        turns.push(page.frame(() => make(() => setSteps(step))))
      expect(page.commits.length).toBeGreaterThan(10)
      // and no turn gets longer for it
      expect(Math.max(...turns)).toBeLessThan(7)
      page.settle()
      // the page and what follows it take each state together
      const steps = page.commits.map(stepOf)
      expect(steps).toEqual(steps.toSorted((a, b) => a - b))
      expect(steps.at(-1)).toBe(60)
    })

  const hosts: TurnHost[] = way === 'state' ? ['native'] : ['native', 'preparing']
  for (const host of hosts)
    for (const newer of ['input', 'a store', 'a concurrent store'])
      test(`One finishes a render of ${way} that ${newer} overtakes at every frame on a ${host} host`, () => {
        using page = pageInTurns(host, {
          concurrentStoreUpdates: newer === 'a concurrent store',
        })
        const { change, useCount } = countingStore()
        const Counter = memo(function Counter() {
          return <b>{`${useCount()}: `}</b>
        })
        let load = (_loaded: boolean) => {}
        function Page() {
          const [loaded, setLoaded] = useState(false)
          load = setLoaded
          return (
            <section>
              <Counter />
              {loaded ? page.cells('row') : null}
            </section>
          )
        }
        page.show(<Page />)
        make(() => load(true))
        for (let frame = 1; frame <= 18; frame++)
          page.frame(() => {
            if (newer === 'input') page.flushSync(change)
            else {
              change()
              page.flushSyncWork()
            }
          })
        const shown = page.commits.findIndex((commit) => commit.endsWith('row'))
        expect(shown).toBeWithin(1, 8)
        page.settle()
        expect(page.commits.at(-1)).toStartWith('18: row')
      })

  test(`One gives a dropped render of ${way} no longer turns than it needs`, () => {
    using page = pageInTurns()
    let press = (_pressed: boolean) => {}
    let load = (_step: number) => {}
    function Button() {
      const [pressed, setPressed] = useState(false)
      press = setPressed
      return <b>{pressed ? 'down ' : 'up '}</b>
    }
    function Page() {
      const [step, setStep] = useState(0)
      load = setStep
      return (
        <section>
          <Button />
          {page.cells(step, 60)}
        </section>
      )
    }
    page.show(<Page />)
    const twoTurns = () => Math.max(page.frame(), page.frame())
    make(() => load(1))
    const turn = twoTurns()
    // a touch drops the render under way, whose next one takes turns twice as long
    const turns = [page.frame(() => page.flushSync(() => press(true))), ...page.settle()]
    expect(Math.max(...turns)).toBeWithin(turn + 1, 2 * turn + 2)
    expect(sum(turns)).toBe(60)
    for (const step of [2, 3]) {
      make(() => load(step))
      expect(twoTurns()).toBe(turn)
      page.settle()
    }
    // a render dropped twice leaves the next one longer turns, but not one a second later
    for (const [step, rest] of [
      [4, 20],
      [6, 100],
    ] as const) {
      make(() => load(step))
      twoTurns()
      for (const pressed of [false, true])
        page.frame(() => page.flushSync(() => press(pressed)))
      page.settle()
      for (let frame = 0; frame < rest; frame++) page.frame()
      make(() => load(step + 1))
      if (rest === 20) expect(twoTurns()).toBeGreaterThan(turn)
      else expect(twoTurns()).toBe(turn)
      page.settle()
    }
  })

  test(`One renders what waited for a dropped render of ${way} with what it dropped`, () => {
    using page = pageInTurns('browser')
    let press = (_pressed: boolean) => {}
    let load = (_step: number) => {}
    const Button = memo(function Button() {
      const [pressed, setPressed] = useState(false)
      press = setPressed
      return pressed ? <b>down </b> : null
    })
    function Page() {
      const [step, setStep] = useState(0)
      load = setStep
      return (
        <section>
          <Button />
          {page.cells(step)}
        </section>
      )
    }
    page.show(<Page />)
    page.frame(() => make(() => load(1)))
    page.frame(() => make(() => load(2)))
    page.frame(() => page.flushSync(() => press(true)))
    page.settle()
    expect(page.commits.map((commit) => [...new Set(commit.split(' '))])).toEqual([
      ['down', '0'],
      ['down', '2'],
    ])
  })

  test(`One renders what waited for a render of ${way} that a promise starts over`, async () => {
    using page = pageInTurns('browser')
    const card = Promise.withResolvers<string>()
    let load = (_step: number) => {}
    function Card() {
      return <b>{`${use(card.promise)} `}</b>
    }
    function Page() {
      const [step, setStep] = useState(0)
      load = setStep
      return (
        <section>
          {step ? (
            <Suspense fallback={null}>
              <Card />
            </Suspense>
          ) : null}
          {page.cells(step)}
        </section>
      )
    }
    page.show(<Page />)
    page.frame(() => make(() => load(1)))
    page.frame(() => make(() => load(2)))
    card.resolve('card')
    await card.promise
    await Promise.resolve()
    page.settle()
    expect(page.commits.map((commit) => [...new Set(commit.split(' '))])).toEqual([
      ['card', '2'],
    ])
  })
}

test('One finishes a transition that a class and the root overtake at every frame', () => {
  using page = pageInTurns()
  let setStep = (_step: number) => {}
  class Page extends Component<{ step: number }, { step: number }> {
    override state = { step: 0 }
    override render() {
      setStep = (step) => this.setState({ step })
      return (
        <section>
          {page.cells(this.state.step)}
          {page.cells(this.props.step, 1)}
        </section>
      )
    }
  }
  page.show(<Page step={0} />)
  for (let step = 1; step <= 60; step++)
    page.frame(() =>
      startTransition(() => {
        setStep(step)
        page.render(<Page step={step} />)
      }),
    )
  expect(page.commits.length).toBeGreaterThan(10)
  page.settle()
  expect(page.commits.map(stepOf).at(-1)).toBe(60)
})

for (const host of ['native', 'browser', 'preparing'] as const)
  for (const [render, count] of [
    ['a short render', 1],
    ['a render that outlasts a frame', 12],
  ] as const)
    test(`One finishes a transition beside ${render} at every frame on a ${host} host`, () => {
      using page = pageInTurns(host)
      let tick = (_time: number) => {}
      let load = (_loaded: boolean) => {}
      const Clock = memo(function Clock() {
        const [time, setTime] = useState(0)
        tick = setTime
        return page.cells(time, count)
      })
      const Rows = memo(function Rows() {
        const [loaded, setLoaded] = useState(false)
        load = setLoaded
        return loaded ? <p>{page.cells('row')}</p> : null
      })
      page.show(
        <section>
          <Clock />
          <Rows />
        </section>,
      )
      const turns: number[] = []
      for (let time = 1; time <= 60; time++) {
        if (time === 7) startTransition(() => load(true))
        turns.push(page.frame(() => tick(time)))
      }
      expect(page.commits.some((commit) => commit.endsWith('row'))).toBe(true)
      // the clock goes on after it, and no turn gets longer
      expect(Number.parseInt(page.commits.at(-1)!)).toBeGreaterThan(50)
      expect(Math.max(...turns)).toBeLessThan(7)
    })

for (const host of ['native', 'browser', 'preparing'] as const)
  test(`One finishes a transition beside a store whose renders outlast a frame on a ${host} host`, () => {
    using page = pageInTurns(host, { concurrentStoreUpdates: true })
    const { change, useCount } = countingStore()
    let load = (_loaded: boolean) => {}
    const Clock = memo(function Clock() {
      return page.cells(useCount())
    })
    const Rows = memo(function Rows() {
      const [loaded, setLoaded] = useState(false)
      load = setLoaded
      return loaded ? <p>{page.cells('row')}</p> : null
    })
    page.show(
      <section>
        <Clock />
        <Rows />
      </section>,
    )
    for (let time = 1; time <= 60; time++) {
      if (time === 7) startTransition(() => load(true))
      page.frame(change)
    }
    expect(page.commits.some((commit) => commit.endsWith('row'))).toBe(true)
    page.settle()
    expect(page.commits.at(-1)).toStartWith('60 ')
  })

test('One goes on drawing a store that changed before the render under way read it', () => {
  using page = pageInTurns('native', { concurrentStoreUpdates: true })
  const first = countingStore()
  const last = countingStore()
  function Last() {
    return last.useCount()
  }
  const Page = memo(function Page() {
    return (
      <section>
        {page.cells(first.useCount())}
        <Last />
      </section>
    )
  })
  page.show(<Page />)
  first.change()
  page.frame()
  page.frame(last.change)
  page.settle()
  expect(page.commits.at(-1)).toEndWith('1 1')
  last.change()
  page.settle()
  expect(page.commits.at(-1)).toEndWith('1 2')
})

test('One keeps to its turns on a page that never rests', () => {
  using page = pageInTurns()
  let show = (_step: number) => {}
  function Page() {
    const [step, setStep] = useState(0)
    show = setStep
    return page.cells(step)
  }
  page.show(<Page />)
  const turns = Array.from({ length: 300 }, (_, step) => page.frame(() => show(step + 1)))
  expect(Math.max(...turns)).toBeLessThan(7)
})

for (const [work, before, after, prepare] of [
  ['the list rows it prepares', 'visible', 'visible', startListPreparation],
  ['the list rows of a screen it shows', 'hidden', 'visible', startListPreparation],
  ['what a hidden screen renders', 'hidden', 'hidden', (set: () => void) => set()],
] as const)
  for (const [host, late] of [
    ['browser', 0],
    ['preparing', 1],
  ] as const)
    test(`One does not hold state back for ${work} on a ${host} host`, () => {
      using page = pageInTurns(host)
      let tick = (_time: number) => {}
      let load = (_loaded: boolean) => {}
      let change = () => {}
      let open = (_opened: boolean) => {}
      const Clock = memo(function Clock() {
        const [time, setTime] = useState(0)
        tick = setTime
        return page.cells(time, 1)
      })
      const Rows = memo(function Rows() {
        const [loaded, setLoaded] = useState(false)
        load = setLoaded
        return loaded ? <p>{page.cells('row')}</p> : null
      })
      const Screen = memo(function Screen() {
        const [mode, setMode] = useState<'visible' | 'hidden'>(before)
        change = () => setMode(after)
        return (
          <Activity mode={mode}>
            <Rows />
          </Activity>
        )
      })
      const Route = memo(function Route() {
        const [opened, setOpened] = useState(false)
        open = setOpened
        return opened ? <p>{page.cells('opened')}</p> : null
      })
      page.show(
        <section>
          <Clock />
          <Screen />
          <Route />
        </section>,
      )
      page.settle()
      prepare(() => load(true))
      page.flushSync(change)
      for (let time = 1; time <= 30; time++) {
        page.frame(() => tick(time))
        if (time === 1) continue
        expect(Number.parseInt(page.commits.at(-1)!)).toBeGreaterThanOrEqual(time - late)
      }
      expect(sum(page.settle())).toBeGreaterThan(0)
      // nor does what it dropped of them lengthen the turns of a transition somebody sees
      startTransition(() => open(true))
      expect(Math.max(...page.settle())).toBeLessThan(7)
      expect(page.commits.at(-1)).toEndWith('opened')
    })

test('One keeps what a hidden screen renders to its turns after input', () => {
  using page = pageInTurns()
  let press = (_presses: number) => {}
  let open = (_opened: boolean) => {}
  let load = (_loaded: boolean) => {}
  const Button = memo(function Button() {
    const [presses, setPresses] = useState(0)
    press = setPresses
    return <b>{`${presses}: `}</b>
  })
  const Route = memo(function Route() {
    const [opened, setOpened] = useState(false)
    open = setOpened
    return opened ? <p>{page.cells('opened')}</p> : null
  })
  const Rows = memo(function Rows() {
    const [loaded, setLoaded] = useState(false)
    load = setLoaded
    return loaded ? <p>{page.cells('row')}</p> : null
  })
  page.show(
    <section>
      <Button />
      <Route />
      <Activity mode="hidden">
        <Rows />
      </Activity>
    </section>,
  )
  page.settle()
  startTransition(() => open(true))
  for (let presses = 1; presses <= 12; presses++)
    page.frame(() => page.flushSync(() => press(presses)))
  expect(page.commits.at(-1)).toEndWith('opened')
  load(true)
  const turns = page.settle()
  expect(sum(turns)).toBe(12)
  expect(Math.max(...turns)).toBeLessThan(7)
})

test('One gives a transition its usual turns after a rest beside a hidden screen that changes', () => {
  using page = pageInTurns()
  let press = (_presses: number) => {}
  let load = (_step: number) => {}
  let change = (_step: number) => {}
  const Button = memo(function Button() {
    const [presses, setPresses] = useState(0)
    press = setPresses
    return <b>{`${presses}: `}</b>
  })
  const Screen = memo(function Screen() {
    const [step, setStep] = useState(0)
    load = setStep
    return <p>{page.cells(step, 60)}</p>
  })
  const Hidden = memo(function Hidden() {
    const [step, setStep] = useState(0)
    change = setStep
    return <p>{page.cells(step, 60)}</p>
  })
  page.show(
    <section>
      <Button />
      <Screen />
      <Activity mode="hidden">
        <Hidden />
      </Activity>
    </section>,
  )
  page.settle()
  let step = 0
  const twoTurns = () => {
    startTransition(() => load(++step))
    return Math.max(page.frame(), page.frame())
  }
  const turn = twoTurns()
  page.settle()
  // state beside it keeps a render of the hidden screen from its end, so the lane never empties
  for (const [rest, beside] of [
    [20, false],
    [100, true],
  ] as const) {
    twoTurns()
    for (let touch = 0; touch < 2; touch++)
      page.frame(() => page.flushSync(() => press(++step)))
    page.settle()
    for (let frame = 0; frame < rest; frame++)
      page.frame(() => {
        change(++step)
        if (beside) press(++step)
      })
    if (rest === 20) expect(twoTurns()).toBeGreaterThan(turn)
    else expect(twoTurns()).toBe(turn)
    page.settle()
  }
})

test('One finishes what a hidden screen was left with once it is shown', () => {
  using page = pageInTurns()
  let tick = (_time: number) => {}
  let load = (_loaded: boolean) => {}
  let show = () => {}
  const Clock = memo(function Clock() {
    const [time, setTime] = useState(0)
    tick = setTime
    return page.cells(time, 1)
  })
  const Rows = memo(function Rows() {
    const [loaded, setLoaded] = useState(false)
    load = setLoaded
    return loaded ? <p>{page.cells('row')}</p> : null
  })
  const Screen = memo(function Screen() {
    const [shown, setShown] = useState(false)
    show = () => setShown(true)
    return (
      <Activity mode={shown ? 'visible' : 'hidden'}>
        <Rows />
      </Activity>
    )
  })
  page.show(
    <section>
      <Clock />
      <Screen />
    </section>,
  )
  page.settle()
  load(true)
  for (let time = 1; time <= 60; time++)
    page.frame(() => {
      if (time === 10) page.flushSync(show)
      tick(time)
    })
  expect(page.commits.at(-1)).toEndWith('row')
})

test('One renders a transition with the list rows it was preparing', () => {
  using page = pageInTurns('preparing')
  let load = (_loaded: boolean) => {}
  let open = (_opened: boolean) => {}
  const Rows = memo(function Rows() {
    const [loaded, setLoaded] = useState(false)
    load = setLoaded
    return loaded ? <p>{page.cells('row')}</p> : null
  })
  function Route() {
    const [opened, setOpened] = useState(false)
    open = setOpened
    return opened ? 'opened' : null
  }
  page.show(
    <section>
      <Rows />
      <Route />
    </section>,
  )
  startListPreparation(() => load(true))
  page.frame()
  startTransition(() => open(true))
  page.settle()
  expect(page.commits).toHaveLength(1)
  expect(page.commits[0]).toEndWith('row opened')
})

test('One finishes a transition while boundaries beside it resolve', async () => {
  using page = pageInTurns()
  const cards = Array.from({ length: 4 }, () => Promise.withResolvers<string>())
  let open = (_opened: boolean) => {}
  let load = (_loaded: boolean) => {}
  function Card({ text }: { text: Promise<string> }) {
    return <b>{`${use(text)} `}</b>
  }
  function Cards() {
    const [opened, setOpened] = useState(false)
    open = setOpened
    if (!opened) return null
    return cards.map(({ promise }, key) => (
      <Suspense key={key} fallback={null}>
        <Card text={promise} />
      </Suspense>
    ))
  }
  const Rows = memo(function Rows() {
    const [loaded, setLoaded] = useState(false)
    load = setLoaded
    return loaded ? <p>{page.cells('row')}</p> : null
  })
  page.show(
    <section>
      <Cards />
      <Rows />
    </section>,
  )
  startTransition(() => open(true))
  page.settle()
  startTransition(() => load(true))
  const turns: number[] = []
  for (const [at, { promise, resolve }] of cards.entries()) {
    turns.push(page.frame())
    resolve(`card${at}`)
    await promise
    await Promise.resolve()
  }
  turns.push(...page.settle())
  expect(sum(turns)).toBe(12)
  expect(page.commits.at(-1)).toStartWith('card0 card1 card2 card3 row')
})

test('One renders what waited for a transition that suspends', () => {
  using page = pageInTurns()
  const never = new Promise<string>(() => {})
  let load = (_step: number) => {}
  function Last({ step }: { step: number }) {
    return step === 1 ? use(never) : null
  }
  function Page() {
    const [step, setStep] = useState(0)
    load = setStep
    return (
      <Suspense fallback="waiting">
        {page.cells(step)}
        <Last step={step} />
      </Suspense>
    )
  }
  page.show(<Page />)
  page.frame(() => startTransition(() => load(1)))
  page.frame(() => startTransition(() => load(2)))
  page.settle()
  expect(page.commits.map(stepOf)).toEqual([2])
})

test('One renders what waited for a render whose commit fails', () => {
  using page = pageInTurns()
  let load = (_step: number) => {}
  function Page() {
    const [step, setStep] = useState(0)
    load = setStep
    return page.cells(step)
  }
  page.show(<Page />)
  page.frame(() => startTransition(() => load(1)))
  page.frame(() => startTransition(() => load(2)))
  page.failNextCommit()
  page.settle()
  expect(page.commits.map(stepOf)).toEqual([2])
})

test('One goes on rendering after an error nobody caught', () => {
  using page = pageInTurns()
  let fail = () => {}
  let open = () => {}
  function Broken() {
    const [broken, setBroken] = useState(false)
    fail = () => setBroken(true)
    if (broken) throw new Error('broken')
    return 'whole'
  }
  function Page() {
    const [opened, setOpened] = useState(false)
    open = () => setOpened(true)
    return opened ? 'opened' : <Broken />
  }
  page.show(<Page />)
  startTransition(fail)
  expect(page.settle).toThrow('broken')
  startTransition(open)
  page.settle()
  expect(page.commits).toEqual(['opened'])
})

test('One shows what a layout effect set before another threw', () => {
  using page = pageInTurns()
  let open = () => {}
  function Sets({ run }: { run?: () => void }) {
    useLayoutEffect(() => run?.(), [run])
    return null
  }
  const fail = () => {
    throw new Error('broken')
  }
  function Page() {
    const [opened, setOpened] = useState(false)
    const [measured, setMeasured] = useState(false)
    const measure = useCallback(() => setMeasured(true), [])
    open = () => setOpened(true)
    return (
      <>
        {measured ? 'measured' : opened ? 'opened' : 'closed'}
        <Sets run={opened ? measure : undefined} />
        <Sets run={opened ? fail : undefined} />
      </>
    )
  }
  page.show(<Page />)
  expect(() => page.flushSync(open)).toThrow('broken')
  page.flushSyncWork()
  expect(page.commits.at(-1)).toBe('measured')
})

test('One shows an urgent update that waited for an effect that threw', () => {
  using page = pageInTurns()
  let go = (_step: number) => {}
  function Page() {
    const [step, setStep] = useState(0)
    go = setStep
    useEffect(() => {
      if (step === 1) throw new Error('broken')
    }, [step])
    return `step ${step}`
  }
  page.show(<Page />)
  page.flushSync(() => go(1))
  expect(() => page.flushSync(() => go(2))).toThrow('broken')
  page.flushSyncWork()
  expect(page.commits).toEqual(['step 1', 'step 2'])
})

test('One ends updates made in every layout effect of commits that throw', () => {
  using page = pageInTurns()
  let open = () => {}
  function Page() {
    const [step, setStep] = useState(0)
    open = () => setStep(1)
    useLayoutEffect(() => {
      if (step) setStep(step + 1)
    })
    useLayoutEffect(() => {
      if (step) throw new Error('broken')
    })
    return `step ${step}`
  }
  page.show(<Page />)
  expect(() => page.flushSync(open)).toThrow('broken')
  const errors = Array.from({ length: 60 }, () => {
    try {
      return page.flushSyncWork()
    } catch (error) {
      return String(error)
    }
  })
  expect(errors).toContain('Error: Maximum update depth exceeded')
  expect(errors.at(-1)).toBeUndefined()
})

test('One lets an update made as a render commits win over one that waited for it', () => {
  using page = pageInTurns()
  let load = (_loaded: boolean) => {}
  let select = (_selected: number) => {}
  const Rows = memo(function Rows() {
    const [loaded, setLoaded] = useState(false)
    load = setLoaded
    return loaded ? page.cells('row') : null
  })
  const Selection = memo(function Selection() {
    const [selected, setSelected] = useState(0)
    select = setSelected
    useLayoutEffect(() => {
      if (selected === 1) setSelected(1)
    }, [selected])
    return selected
  })
  page.show(
    <section>
      <Rows />
      <Selection />
    </section>,
  )
  page.frame(() =>
    startTransition(() => {
      load(true)
      select(1)
    }),
  )
  page.frame(() => startTransition(() => select(2)))
  page.settle()
  expect(page.commits.at(-1)).toEndWith('row 1')
})

test('One attributes an update that waited to what made it, when it was made', () => {
  using page = pageInTurns('native', { traced: true })
  const passes: { causes?: number; updateAge?: number }[] = []
  function journal(
    lane: number,
    causes: number,
    renderMs: number,
    yields: number,
    component: string,
    updateAge: number,
  ): boolean
  function journal(completed?: boolean): void
  function journal(
    _lane?: number | boolean,
    causes?: number,
    _renderMs?: number,
    _yields?: number,
    _component?: string,
    updateAge?: number,
  ) {
    passes.push({ causes, updateAge })
    return false
  }
  let load = (_step: number) => {}
  function Page() {
    const [step, setStep] = useState(0)
    load = setStep
    return page.cells(step)
  }
  page.show(<Page />)
  globalThis.__oneJournalReactPass = journal
  try {
    page.frame(() => startTransition(() => load(1)))
    page.frame(() => runWithInput(() => startTransition(() => load(2))))
    page.settle()
  } finally {
    globalThis.__oneJournalReactPass = undefined
  }
  expect(page.commits.map(stepOf)).toEqual([1, 2])
  const causes = page.renders.filter(({ name }) => name === 'Page')
  expect(causes.map(({ hook, trigger }) => [hook, trigger])).toEqual([
    ['useState', 'update'],
    ['useState', 'input'],
  ])
  // 2 is state and 64 the input it was set in
  expect(passes.map((pass) => pass.causes)).toEqual([2, 2 | 64])
  // set in the second frame and shown in the sixth
  expect(passes[1]?.updateAge).toBeWithin(4 * 16, 5 * 16)
})

test('One keeps an update that waits for the frame a retry waits for', async () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  const frame = () => {
    for (const callback of frames.splice(0)) callback(0)
    while (work.length) {
      const rest = work.shift()!(false)
      if (rest) work.unshift(rest)
    }
  }
  try {
    const renderer = createRenderer(memoryHost, {
      scheduler: {
        schedule(task) {
          work.push(task)
          return () => {
            const index = work.indexOf(task)
            if (index !== -1) work.splice(index, 1)
          }
        },
        shouldYield: () => false,
      },
    })
    const container = memoryContainer()
    const root = renderer.createRoot(
      container,
      null,
      (render) => void requestAnimationFrame(render),
    )
    const loaded = Promise.withResolvers<string>()
    let load = (_value: boolean) => {}
    let label = (_value: string) => {}
    function Loaded() {
      return <b>{use(loaded.promise)}</b>
    }
    function Page() {
      const [loading, setLoading] = useState(false)
      const [text, setText] = useState('first ')
      load = setLoading
      label = setText
      return (
        <section>
          {text}
          <Suspense fallback="waiting">{loading ? <Loaded /> : 'idle'}</Suspense>
        </section>
      )
    }
    renderer.flushSync(() => root.render(<Page />))
    load(true)
    frame()
    expect(textContent(container)).toBe('first waiting')
    loaded.resolve('ready')
    await loaded.promise
    await Promise.resolve()
    label('second ')
    frame()
    expect(textContent(container)).toBe('second ready')
  } finally {
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One commits an urgent update when a store read differs outside render', () => {
  const work: Work[] = []
  const renderer = createRenderer(memoryHost, {
    concurrentStoreUpdates: true,
    scheduler: {
      schedule(task) {
        work.push(task)
        return () => {
          const index = work.indexOf(task)
          if (index !== -1) work.splice(index, 1)
        }
      },
      shouldYield: () => false,
    },
  })
  const container = memoryContainer()
  const root = renderer.createRoot(container)
  let snapshot: { clips: string[] } = { clips: [] }
  const listeners = new Set<() => void>()
  const subscribe = (listener: () => void) => {
    listeners.add(listener)
    return () => {
      listeners.delete(listener)
    }
  }
  // valtio's useSnapshot: outside render it keeps the committed snapshot while
  // the keys the component read are unchanged, and only a layout effect advances it
  function useSnapshot() {
    const last = useRef<typeof snapshot | undefined>(undefined)
    let inRender = true
    const value = useSyncExternalStore(subscribe, () =>
      !inRender && last.current && last.current.clips.length === snapshot.clips.length
        ? last.current
        : snapshot,
    )
    inRender = false
    useLayoutEffect(() => {
      last.current = value
    })
    return value
  }
  let renders = 0
  let open = () => {}
  function Library() {
    if (++renders > 20) throw new Error('render loop')
    const { clips } = useSnapshot()
    const [shown, setShown] = useState(false)
    open = () => setShown(true)
    return <span>{`${shown ? 'ready' : 'open'} ${clips.length}`}</span>
  }
  renderer.flushSync(() => root.render(<Library />))
  root.flushEffects()
  snapshot = { clips: [] }
  for (const listener of listeners) listener()
  renders = 0
  renderer.flushSync(() => open())
  expect(textContent(container)).toBe('ready 0')
  expect(renders).toBeLessThan(4)
})

test('One publishes a layout effect store write across roots before the next frame', async () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const renderer = createRenderer(memoryHost, {
      concurrentStoreUpdates: true,
      scheduler: {
        schedule(task) {
          work.push(task)
          return () => {
            const index = work.indexOf(task)
            if (index !== -1) work.splice(index, 1)
          }
        },
        shouldYield: () => false,
      },
    })
    const container = memoryContainer()
    const root = renderer.createRoot(container)
    const otherContainer = memoryContainer()
    const otherRoot = renderer.createRoot(otherContainer)
    let version = 0
    const listeners = new Set<() => void>()
    const subscribe = (listener: () => void) => {
      listeners.add(listener)
      return () => {
        listeners.delete(listener)
      }
    }
    const Reader = memo(function Reader() {
      return <span>{useSyncExternalStore(subscribe, () => version)}</span>
    })
    let select = (_value: number) => {}
    function Writer() {
      const [selected, setSelected] = useState(0)
      select = setSelected
      useLayoutEffect(() => {
        version = selected
        for (const listener of listeners) listener()
      }, [selected])
      return <em>{selected}</em>
    }
    renderer.flushSync(() => {
      otherRoot.render(<Reader />)
      root.render(
        <section>
          <Reader />
          <Writer />
        </section>,
      )
    })
    root.flushEffects()
    otherRoot.flushEffects()
    expect(textContent(container)).toBe('00')
    expect(textContent(otherContainer)).toBe('0')
    startTransition(() => select(1))
    while (work.length) work.shift()!(false)
    await Promise.resolve()
    expect(textContent(container)).toBe('11')
    expect(textContent(otherContainer)).toBe('1')
    expect(frames.length).toBe(0)
  } finally {
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One resumes a new Suspense boundary when its lazy import resolves before commit', async () => {
  const work = new Set<Work>()
  let shouldYield = false
  const lazyModule = Promise.withResolvers<{ default: () => ReactNode }>()
  const Deferred = lazy(() => {
    shouldYield = true
    return lazyModule.promise
  })
  const container = memoryContainer()
  const renderer = createRenderer(memoryHost, {
    scheduler: {
      schedule(task) {
        work.add(task)
        return () => {
          work.delete(task)
        }
      },
      shouldYield: () => shouldYield,
    },
  })
  const root = renderer.createRoot(container)
  renderer.flushSync(() => root.render(<span>home</span>))
  startTransition(() =>
    root.render(
      <Suspense fallback={<span>waiting</span>}>
        <Deferred />
      </Suspense>,
    ),
  )
  const [first] = work
  if (!first) throw new Error('expected a scheduled transition')
  work.delete(first)
  const continuation = first(false)
  expect(shouldYield).toBe(true)
  expect(textContent(container)).toBe('home')
  if (!continuation) throw new Error('expected the transition to yield')
  work.add(continuation)

  lazyModule.resolve({ default: () => <span>ready</span> })
  await lazyModule.promise
  shouldYield = false
  for (const task of [...work]) {
    work.delete(task)
    const next = task(false)
    if (next) work.add(next)
  }
  expect(textContent(container)).toBe('ready')
  expect(work.size).toBe(0)
})

test('One publishes store peers through a suspended store update', async () => {
  const frames: FrameRequestCallback[] = []
  const work = new Set<Work>()
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const container = memoryContainer()
    const renderer = createRenderer(memoryHost, {
      concurrentStoreUpdates: true,
      scheduler: {
        schedule(task) {
          work.add(task)
          return () => {
            work.delete(task)
          }
        },
        shouldYield: () => false,
      },
    })
    const root = renderer.createRoot(container)
    function store() {
      let version = 0
      const listeners = new Set<() => void>()
      return {
        read: () => version,
        subscribe(listener: () => void) {
          listeners.add(listener)
          return () => {
            listeners.delete(listener)
          }
        },
        put(next: number) {
          version = next
          for (const listener of listeners) listener()
        },
      }
    }
    const shared = store()
    const independent = store()
    const loaded = Promise.withResolvers<void>()
    const navigated = Promise.withResolvers<void>()
    let attempts = 0
    let input = (_value: string) => {}
    let navigate = () => {}
    let showDetails = () => {}
    function SlowReader() {
      const [detail, setDetail] = useState(false)
      showDetails = () => startTransition(() => setDetail(true))
      const version = useSyncExternalStore(shared.subscribe, shared.read)
      if (version === 2) {
        attempts++
        use(loaded.promise)
      }
      return (
        <span>
          slow:{version} {detail ? 'details ' : ''}
        </span>
      )
    }
    function SharedReader() {
      return (
        <span>shared:{useSyncExternalStore(shared.subscribe, () => shared.read())} </span>
      )
    }
    function IndependentReader() {
      return (
        <span>
          other:{useSyncExternalStore(independent.subscribe, independent.read)}{' '}
        </span>
      )
    }
    function Route() {
      const [next, setNext] = useState(false)
      navigate = () => startTransition(() => setNext(true))
      if (next) use(navigated.promise)
      return <span>{next ? 'next' : 'route'} </span>
    }
    function Input() {
      const [value, setValue] = useState('empty')
      input = setValue
      return <span>{value}</span>
    }
    function drain() {
      for (const frame of frames.splice(0)) frame(0)
      for (let turn = 0; work.size && turn < 10; turn++) {
        for (const task of [...work]) {
          work.delete(task)
          const next = task(false)
          if (next) work.add(next)
        }
      }
      expect(work.size).toBe(0)
    }
    renderer.flushSync(() =>
      root.render(
        <main>
          <Suspense fallback={<span>loading </span>}>
            <SlowReader />
          </Suspense>
          <SharedReader />
          <IndependentReader />
          <Suspense fallback={<span>navigating </span>}>
            <Route />
          </Suspense>
          <Input />
        </main>,
      ),
    )
    root.flushEffects()
    const commits: string[] = [textContent(container)]
    container.notify = () => {
      commits.push(textContent(container))
    }

    navigate()
    shared.put(2)
    independent.put(2)
    runWithInput(() => input('draft'))
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('slow:0 shared:0 other:0 route draft')
    drain()
    expect(textContent(container)).toBe('loading shared:2 other:2 route draft')
    expect(attempts).toBeGreaterThan(0)
    const suspendedAttempts = attempts

    independent.put(3)
    drain()
    expect(textContent(container)).toBe('loading shared:2 other:3 route draft')
    expect(attempts).toBe(suspendedAttempts)

    navigated.resolve()
    await navigated.promise
    drain()
    expect(textContent(container)).toBe('loading shared:2 other:3 next draft')
    showDetails()
    drain()
    expect(textContent(container)).toBe('loading shared:2 other:3 next draft')

    shared.put(3)
    loaded.resolve()
    await loaded.promise
    drain()
    expect(textContent(container)).toBe('slow:3 details shared:3 other:3 next draft')
    for (const commit of commits) {
      expect(commit).not.toContain('navigating')
      if (commit.startsWith('slow:'))
        expect(commit).toMatch(/^slow:(\d+) (?:details )?shared:\1 /)
    }
  } finally {
    globalThis.requestAnimationFrame = oldRaf
  }
})

test('One attributes urgent updates, explicit transitions, and store consistency', () => {
  const container = memoryContainer()
  const tasks = new Set<Work>()
  const calls: Array<{ op: string; payload: unknown }> = []
  let active = true
  let interacting = false
  const renderer = createRenderer(memoryHost, {
    scheduler: {
      schedule(work) {
        tasks.add(work)
        return () => {
          tasks.delete(work)
        }
      },
      shouldYield: () => false,
    },
    diagnostics: {
      active: () => active,
      interactionActive: () => interacting,
      highlightsEnabled: () => true,
      highlightNodeId(node) {
        if (node.parent && typeof node.props.nodeId === 'number') return node.props.nodeId
      },
      commit(host, renders, highlights) {
        recordDevRenders(renders, interacting)
        calls.push({
          op: 'commit',
          payload: {
            commit: host.commits,
            components: summarizeComponentRenders(renders, true),
          },
        })
        if (highlights.length) calls.push({ op: 'renderHighlights', payload: highlights })
      },
    },
  })
  const root = renderer.createRoot(container)
  const context = createContext(0)
  const readerId = 4_294_967_300
  let setCount = (_value: number) => {}
  let increment = () => {}
  let snapshot = 0
  let mutateStoreInTransition = false
  let notify = () => {}
  const subscribe = (listener: () => void) => {
    notify = listener
    return () => {
      notify = () => {}
    }
  }
  const Reader = memo(function Reader() {
    const count = useContext(context)
    if (count === 1) {
      const end = performance.now() + 5
      while (performance.now() < end) {}
    }
    return <output {...{ nodeId: readerId }}>{count}</output>
  })
  const Row = memo(function Row({ id }: { id: number }) {
    return <i {...{ nodeId: id }} />
  })
  function Rows() {
    return [<Row key="a" id={8} />, <Row key="b" id={9} />]
  }
  function Store() {
    const value = useSyncExternalStore(subscribe, () => snapshot)
    return <span {...{ nodeId: 7 }}>{value}</span>
  }
  function StoreMutator({ total }: { total: number }) {
    if (total === 3 && mutateStoreInTransition) {
      mutateStoreInTransition = false
      snapshot = 6
    }
    return null
  }
  function Scene() {
    const [count, set] = useState(0)
    const [total, dispatch] = useReducer((value: number) => value + 1, 0)
    const [layout, setLayout] = useState(0)
    setCount = set
    increment = dispatch
    useLayoutEffect(() => {
      if (count === 2) setLayout(2)
    }, [count])
    return (
      <main {...{ nodeId: 6 }}>
        <context.Provider value={count}>
          <Reader />
        </context.Provider>
        <Store />
        <StoreMutator total={total} />
        <Rows />
        {total}:{layout}
      </main>
    )
  }

  const runTasks = () => {
    for (const task of [...tasks]) {
      tasks.delete(task)
      const continuation = task(true)
      if (continuation) tasks.add(continuation)
    }
  }
  const expectSample = (name: string, sample: object) => {
    expect(calls).toContainEqual(
      expect.objectContaining({
        op: 'commit',
        payload: expect.objectContaining({
          components: expect.arrayContaining([
            expect.objectContaining({
              name,
              count: 1,
              durationMs: expect.any(Number),
              samples: [expect.objectContaining(sample)],
            }),
          ]),
        }),
      }),
    )
  }
  const expectHighlight = (
    nodeId: number,
    kind: string,
    label: string,
    container = expect.any(Boolean),
  ) => {
    expect(calls).toContainEqual({
      op: 'renderHighlights',
      payload: expect.arrayContaining([
        expect.objectContaining({
          nodeId,
          kind,
          label,
          container,
          ms: expect.any(Number),
        }),
      ]),
    })
  }
  const highlightedNodes = () =>
    calls.flatMap(({ op, payload }) =>
      op === 'renderHighlights' && Array.isArray(payload)
        ? payload.map((highlight) => highlight.nodeId)
        : [],
    )

  setDevRenderCapture(true)
  try {
    renderer.flushSync(() => root.render(<Scene />))
    root.flushEffects()
    expect(textContent(container)).toBe('000:0')
    expectSample('Scene', { lane: 'Urgent', trigger: 'root.render' })
    calls.length = 0

    increment()
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('001:0')
    expectSample('Scene', { lane: 'Urgent', hook: 'useReducer', trigger: 'update' })
    // Reader and both rows bailed out: Scene's box flashes as a container and
    // the rows Rows rendered around stay dark
    expectHighlight(6, 'sync', 'Scene', true)
    expect(highlightedNodes()).not.toContain(readerId)
    expect(highlightedNodes()).not.toContain(8)
    expect(highlightedNodes()).not.toContain(9)
    calls.length = 0

    startTransition(() => {
      snapshot = 5
      notify()
    })
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('051:0')
    expectSample('Store', {
      lane: 'Urgent',
      hook: 'useSyncExternalStore',
      trigger: 'update',
    })
    expectHighlight(7, 'sync', 'Store', false)
    calls.length = 0

    startTransition(increment)
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('051:0')
    expect(calls).toEqual([])
    runTasks()
    expect(textContent(container)).toBe('052:0')
    expectSample('Scene', { lane: 'Transition', hook: 'useReducer', trigger: 'update' })
    expectHighlight(6, 'transition', 'Scene')
    calls.length = 0

    interacting = true
    startTransition(() => setCount(1))
    interacting = false
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('052:0')
    runTasks()
    expect(textContent(container)).toBe('152:0')
    expectSample('Scene', { lane: 'Transition', hook: 'useState', interaction: true })
    expectSample('Reader', { lane: 'Transition', hook: 'useContext', interaction: true })
    expectHighlight(readerId, 'slow', 'Reader')
    calls.length = 0

    mutateStoreInTransition = true
    startTransition(increment)
    runTasks()
    expect(textContent(container)).toBe('152:0')
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('162:0')
    expectSample('Store', {
      lane: 'Urgent',
      hook: 'useSyncExternalStore',
      trigger: 'store consistency',
    })
    expectHighlight(7, 'sync', 'Store')
    calls.length = 0
    runTasks()
    expect(textContent(container)).toBe('163:0')
    expectSample('Scene', { lane: 'Transition', hook: 'useReducer', trigger: 'update' })
    calls.length = 0

    runWithInput(() => setCount(2))
    renderer.flushSyncWork()
    expect(textContent(container)).toBe('263:2')
    expectSample('Scene', { lane: 'Urgent', hook: 'useState', trigger: 'input' })
    expectSample('Scene', {
      lane: 'Urgent',
      hook: 'useState',
      trigger: 'useLayoutEffect',
    })
    expectHighlight(6, 'sync', 'Scene')
    expect(recentDevRenders()).toContainEqual(
      expect.objectContaining({
        name: 'Reader',
        hook: 'useContext',
        kind: 'slow',
        count: 1,
        duringInteraction: true,
      }),
    )
    clearDevRenders()
    expect(recentDevRenders()).toEqual([])
    calls.length = 0

    renderer.flushSync(increment)
    expect(textContent(container)).toBe('264:2')
    expectSample('Scene', { lane: 'Urgent', hook: 'useReducer', trigger: 'flushSync' })
    calls.length = 0
    active = false
    renderer.flushSync(increment)
    expect(textContent(container)).toBe('265:2')
    expect(calls).toEqual([])
  } finally {
    setDevRenderCapture(false)
    clearDevRenders()
    renderer.flushSync(() => root.render(null))
    root.flushEffects()
  }
})

test('One does not mark fibers mounted or strand refs when resetAfterCommit throws', () => {
  const container = memoryContainer()
  const errors: string[] = []
  let failFlush = true
  let trigger: (next: number) => void = () => {}
  const renderer = createRenderer(
    {
      ...memoryHost,
      resetAfterCommit(target) {
        memoryHost.resetAfterCommit(target)
        if (failFlush) {
          failFlush = false
          throw new TypeError('native flush failed')
        }
      },
    },
    {
      scheduler: {
        schedule: (work) => {
          queueMicrotask(() => work(false))
          return () => {}
        },
        shouldYield: () => false,
      },
      onUncaughtError: (error) => errors.push(String(error)),
    },
  )
  function Box(props: { ref: RefObject<HTMLDivElement | null> }) {
    return <div ref={props.ref} />
  }
  function SafeArea() {
    const ref = useRef<HTMLDivElement | null>(null)
    const [, setCount] = useState(0)
    trigger = setCount
    useLayoutEffect(() => {
      if (!ref.current) throw new Error('missing host ref')
    }, [])
    const memoBox = useRef<ReactNode>(null)
    memoBox.current ??= <Box ref={ref} />
    return memoBox.current
  }

  const root = renderer.createRoot(container)
  renderer.flushSync(() => root.render(<SafeArea />))
  expect(errors).toEqual(['TypeError: native flush failed'])
  renderer.flushSync(() => trigger(1))
  expect(errors).toEqual(['TypeError: native flush failed'])
  renderer.flushSync(() => root.render(<SafeArea />))
  expect(errors).toEqual(['TypeError: native flush failed'])
})

test('One schedules background state after a host frame and commits input first', async () => {
  const container = memoryContainer()
  const frames: (() => void)[] = []
  const tasks: Work[] = []
  const renderer = createRenderer(memoryHost, {
    scheduler: {
      schedule(work) {
        tasks.push(work)
        return () => {}
      },
      shouldYield: () => false,
    },
  })
  const root = renderer.createRoot(container, null, (frame) => frames.push(frame))
  let update: ((suffix: string) => void) | undefined
  function Scene() {
    const [text, setText] = useState('')
    update = (suffix) => setText((previous) => previous + suffix)
    return <span>{text}</span>
  }
  renderer.flushSync(() => root.render(<Scene />))
  update!('a')
  update!('b')
  await Promise.resolve()
  expect(textContent(container)).toBe('')
  expect(frames).toHaveLength(1)
  expect(tasks).toHaveLength(0)

  runWithInput(() => update!('c'))
  renderer.flushSyncWork()
  expect(textContent(container)).toBe('c')
  renderer.flushSync(() => update!('d'))
  expect(textContent(container)).toBe('cd')

  frames.shift()!()
  expect(textContent(container)).toBe('cd')
  tasks.shift()!(false)
  expect(textContent(container)).toBe('abcd')
})

test('One diagnostics report reparented subtrees at the highest ancestor without flagging normal commits', () => {
  const container = memoryContainer()
  const commits: ReturnType<typeof summarizeComponentRenders>[] = []
  const renderer = createRenderer(memoryHost, {
    scheduler: {
      schedule: (work) => {
        queueMicrotask(() => work(false))
        return () => {}
      },
      shouldYield: () => false,
    },
    diagnostics: {
      active: () => true,
      interactionActive: () => false,
      commit(_host, renders) {
        commits.push(summarizeComponentRenders(renders, true))
      },
    },
  })
  function Leaf({ label }: { label: string }) {
    return <span>{label}</span>
  }
  function Section({ label }: { label: string }) {
    return (
      <section>
        <Leaf label={label} />
      </section>
    )
  }
  function App({
    sectionKey,
    wrapped,
    label,
    show = true,
  }: {
    sectionKey: string
    wrapped: boolean
    label: string
    show?: boolean
  }) {
    if (!show) return null
    const content = <Section key={sectionKey} label={label} />
    return wrapped ? <div>{content}</div> : content
  }

  const root = renderer.createRoot(container)
  // initial mount: no reparenting
  renderer.flushSync(() => root.render(<App sectionKey="a" wrapped={false} label="v1" />))
  expect(commits.at(-1)?.filter((c) => c.reparented)).toEqual([])

  // ordinary update: no reparenting
  renderer.flushSync(() => root.render(<App sectionKey="a" wrapped={false} label="v2" />))
  expect(commits.at(-1)?.filter((c) => c.reparented)).toEqual([])

  // key change on Section: rolled up to Section (subtree=2), Leaf not duplicated
  renderer.flushSync(() => root.render(<App sectionKey="b" wrapped={false} label="v2" />))
  expect(
    commits
      .at(-1)
      ?.filter((c) => c.reparented)
      .map((c) => ({ name: c.name, reparented: c.reparented })),
  ).toEqual([
    {
      name: 'Section',
      reparented: {
        count: 1,
        maxSubtree: 2,
        keyChanged: true,
        previousParent: 'App',
        nextParent: 'App',
      },
    },
  ])

  // wrapper change (App -> div): rolled up to Section (subtree=2)
  renderer.flushSync(() => root.render(<App sectionKey="b" wrapped={true} label="v2" />))
  expect(
    commits
      .at(-1)
      ?.filter((c) => c.reparented)
      .map((c) => ({ name: c.name, reparented: c.reparented })),
  ).toEqual([
    {
      name: 'Section',
      reparented: {
        count: 1,
        maxSubtree: 2,
        keyChanged: false,
        previousParent: 'App',
        nextParent: 'div',
      },
    },
  ])

  // clean unmount: no reparenting
  renderer.flushSync(() =>
    root.render(<App sectionKey="b" wrapped={true} label="v2" show={false} />),
  )
  expect(commits.at(-1)?.filter((c) => c.reparented)).toEqual([])
})

test('One keeps its measured frame interval across idle gaps and commits once native preparation finishes', () => {
  const frames: FrameRequestCallback[] = []
  const work: Work[] = []
  let now = 1000
  const clock = spyOn(performance, 'now').mockImplementation(() => now)
  const oldRaf = globalThis.requestAnimationFrame
  globalThis.requestAnimationFrame = (callback) => frames.push(callback)
  try {
    const container = memoryContainer()
    let nativeSteps = 0
    const renderer = createRenderer(
      {
        ...memoryHost,
        prepareInitialInstance: memoryHost.createInstance,
        prepareDetachedTree() {
          return {
            *prepare(): HostPreparation {
              // 3 native steps of 3 ms each: fills one 16 ms frame (13 ms budget) once
              // the display interval is known, then finishes with no extra native work.
              for (let i = 0; i < 3; i++) {
                nativeSteps++
                now += 3
                yield 'native'
              }
            },
            discard() {},
          }
        },
      },
      {
        scheduler: {
          schedule(task) {
            work.push(task)
            return () => {}
          },
          shouldYield: () => false,
        },
      },
    )
    const root = renderer.createRoot(container)
    let setPage = (_value: string) => {}
    function App() {
      const [page, updatePage] = useState('home')
      setPage = updatePage
      return (
        <main>
          <section key={page}>{page}</section>
        </main>
      )
    }
    renderer.flushSync(() => root.render(<App />))

    // first transition measures the 16 ms frame interval across consecutive resumes.
    startTransition(() => setPage('a'))
    while (work.length || frames.length) {
      const task = work.shift()
      if (task) task(false)
      else {
        now += 16
        frames.shift()!(now)
      }
    }
    expect(textContent(container)).toBe('a')

    // after a 5 s idle gap, the next transition should keep the 16 ms budget on its first
    // resumed slice (running all remaining native steps in one frame) and commit immediately
    // on the next frame without yielding an extra empty frame.
    now += 5000
    nativeSteps = 0
    let resumeFrames = 0
    startTransition(() => setPage('b'))
    work.shift()!(false) // initial 2 ms slice runs step 1 (3 ms) and yields
    expect(nativeSteps).toBe(1)
    expect(frames).toHaveLength(1)

    now += 16
    resumeFrames++
    frames.shift()!(now)
    work.shift()!(false) // first resumed slice has 13 ms budget: runs steps 2 & 3, finishes, yields once
    expect(nativeSteps).toBe(3)
    expect(textContent(container)).toBe('a')
    expect(frames).toHaveLength(1)

    now += 16
    resumeFrames++
    frames.shift()!(now)
    work.shift()!(false) // preparation is already done with no native work this slice -> commits immediately
    expect(textContent(container)).toBe('b')
    expect(frames).toHaveLength(0)
    expect(resumeFrames).toBe(2)
  } finally {
    clock.mockRestore()
    globalThis.requestAnimationFrame = oldRaf
  }
})

describe('same-frame native updates', () => {
  const { requestAnimationFrame: hostAnimationFrame } = globalThis
  afterEach(() => {
    globalThis.requestAnimationFrame = hostAnimationFrame
    globalThis.__peachFrameTakesUpdates = undefined
  })

  const promisesSettled = () => Bun.sleep(0)

  async function mount(
    page: ReactNode,
    {
      saysWhatItsFrameTakes = true,
      concurrentStoreUpdates = false,
      turn = Infinity,
      full = false,
    } = {},
  ) {
    const callbacks: FrameRequestCallback[] = []
    const tasks: Work[] = []
    const container = memoryContainer()
    const drawn: string[] = []
    let takesUpdates = false
    let left = Infinity
    globalThis.requestAnimationFrame = (callback) => callbacks.push(callback)
    if (saysWhatItsFrameTakes) globalThis.__peachFrameTakesUpdates = () => takesUpdates
    const renderer = createRenderer(memoryHost, {
      concurrentStoreUpdates,
      scheduler: {
        schedule(task) {
          tasks.push(task)
          return () => {
            const at = tasks.indexOf(task)
            if (at !== -1) tasks.splice(at, 1)
          }
        },
        shouldYield: () => left-- <= 0,
      },
    })
    const runTask = async () => {
      const rest = tasks.shift()?.(false)
      if (rest) tasks.unshift(rest)
      await promisesSettled()
    }
    const runTasks = async () => {
      while (tasks.length) await runTask()
    }
    const root = renderer.createRoot(container, null, renderWithFrame)
    renderer.flushSync(() => root.render(page))
    await runTasks()
    return async (frames: number) => {
      for (let frame = 0; frame < frames; frame++) {
        left = turn
        takesUpdates = true
        for (const callback of callbacks.splice(0)) callback(frame * 16)
        await promisesSettled()
        takesUpdates = false
        await runTask()
        drawn.push(textContent(container))
        if (!full) await runTasks()
      }
      return drawn
    }
  }

  function Clock() {
    const [step, setStep] = useState(0)
    useEffect(() => {
      const tick = () => {
        setStep((last) => last + 1)
        requestAnimationFrame(tick)
      }
      requestAnimationFrame(tick)
    }, [])
    return <output>{step}</output>
  }

  test('a page that sets state in each animation frame draws a new step in each', async () => {
    const frames = await mount(<Clock />)
    expect(await frames(5)).toEqual(['1', '2', '3', '4', '5'])
  })

  test('so does one whose effects ask for the next step', async () => {
    function Chain() {
      const [step, setStep] = useState(0)
      useEffect(() => void requestAnimationFrame(() => setStep(step + 1)), [step])
      return <output>{step}</output>
    }
    const frames = await mount(<Chain />)
    expect(await frames(5)).toEqual(['1', '2', '3', '4', '5'])
  })

  test('so does one that waits until the last step is committed', async () => {
    let show = (_step: number) => {}
    let committed = () => {}
    function Stage() {
      const [step, setStep] = useState(0)
      show = setStep
      useLayoutEffect(() => committed(), [step])
      return <output>{step}</output>
    }
    const play = async () => {
      for (let step = 1; ; step++) {
        await new Promise(requestAnimationFrame)
        const done = new Promise<void>((resolve) => (committed = resolve))
        show(step)
        await done
      }
    }
    const frames = await mount(<Stage />)
    void play()
    expect(await frames(5)).toEqual(['1', '2', '3', '4', '5'])
  })

  test('updates made once react had its turn share the render of the next frame', async () => {
    let renders = 0
    function Echo() {
      const [step, setStep] = useState(0)
      const [echo, setEcho] = useState('')
      const [length, setLength] = useState(0)
      renders++
      useEffect(() => void requestAnimationFrame(() => setStep(1)), [])
      useLayoutEffect(() => {
        if (!step) return
        void Promise.resolve()
          .then(() => setEcho('one'))
          .then(() => setLength(3))
      }, [step])
      return <output>{`${step}${echo}${length}`}</output>
    }
    const frames = await mount(<Echo />)
    expect(await frames(3)).toEqual(['10', '1one3', '1one3'])
    expect(renders).toBe(3)
  })

  test('an update made between frames waits for the next', async () => {
    let show = (_step: number) => {}
    function Stage() {
      const [step, setStep] = useState(0)
      show = setStep
      return <output>{step}</output>
    }
    const frames = await mount(<Stage />)
    await frames(1)
    show(1)
    show(2)
    expect(await frames(1)).toEqual(['0', '2'])
  })

  test('a host that cannot say what its frame takes draws an update with the next', async () => {
    const frames = await mount(<Clock />, { saysWhatItsFrameTakes: false })
    expect(await frames(5)).toEqual(['0', '2', '2', '4', '4'])
  })

  function tickingStore() {
    let value = 0
    const listeners = new Set<() => void>()
    const subscribe = (listener: () => void) => {
      listeners.add(listener)
      return () => void listeners.delete(listener)
    }
    const start = (changed?: (value: number) => void) => {
      const tick = () => {
        value++
        for (const listener of listeners) listener()
        changed?.(value)
        requestAnimationFrame(tick)
      }
      requestAnimationFrame(tick)
    }
    return { start, useValue: () => useSyncExternalStore(subscribe, () => value) }
  }

  for (const concurrentStoreUpdates of [false, true])
    test(`a store that changes in each animation frame draws in each, its updates ${concurrentStoreUpdates ? '' : 'not '}concurrent`, async () => {
      const { start, useValue } = tickingStore()
      const Reader = () => <output>{useValue()}</output>
      const frames = await mount(<Reader />, { concurrentStoreUpdates })
      start()
      expect(await frames(5)).toEqual(['1', '2', '3', '4', '5'])
    })

  test('a store and a state that change in one frame share its render', async () => {
    const { start, useValue } = tickingStore()
    let renders = 0
    let show = (_step: number) => {}
    function Page() {
      const [step, setStep] = useState(0)
      show = setStep
      renders++
      return <output>{`${useValue()}:${step}`}</output>
    }
    const frames = await mount(<Page />, { concurrentStoreUpdates: true })
    start((value) => show(value))
    expect(await frames(3)).toEqual(['1:1', '2:2', '3:3'])
    expect(renders).toBe(4)
  })

  test('a store that changes in each frame of a slow render is drawn all the same', async () => {
    const { start, useValue } = tickingStore()
    const Cell = memo(function Cell({ value }: { value: number }) {
      return <i>{`${value} `}</i>
    })
    function Page() {
      const value = useValue()
      return Array.from({ length: 12 }, (_, key) => <Cell key={key} value={value} />)
    }
    const frames = await mount(<Page />, {
      concurrentStoreUpdates: true,
      turn: 25,
      full: true,
    })
    start()
    const drawn = [...new Set(await frames(40))].map(
      (page) => new Set(page.trim().split(' ')),
    )
    expect(drawn.length).toBeGreaterThan(5)
    expect(drawn.every((values) => values.size === 1)).toBe(true)
  })
})

describe('native controls', () => {
  type Style = Parameters<typeof styleRecord>[0]

  const runtime = process.env.ONE_REACT_RUNTIME
  const { __peachCall } = globalThis
  const layouts = swiftUISchemaLayouts({ components: [] })
  let sent: number[][] = []

  beforeAll(() => {
    process.env.ONE_REACT_RUNTIME = 'one'
    Object.assign(globalThis, {
      __peachCall(name: string, ...args: unknown[]) {
        if (name === 'swiftUIControl') return layouts[String(args[0])]
        if (name === 'container' && args[2] instanceof Uint8Array)
          sent.push(fieldsOf(args[2]))
      },
    })
  })
  afterAll(() => {
    if (runtime === undefined) delete process.env.ONE_REACT_RUNTIME
    else process.env.ONE_REACT_RUNTIME = runtime
    Object.assign(globalThis, { __peachCall })
  })

  const SURFACE = 1
  const TEAL = 0xff008080
  const CRIMSON = 0xffdc143c

  const channel = (color: number, shift: number) => ((color >>> shift) & 255) / 255
  const tinted = (color: number): Style => [
    {
      field: styleField('tintColor'),
      unit: StyleUnit.number,
      value: [channel(color, 16), channel(color, 8), channel(color, 0), 1],
    },
  ]
  const spaced = (points: number): Style => [
    { field: styleField('lineHeight'), unit: StyleUnit.number, value: [points, 0, 0, 0] },
  ]
  const drawnByThePage: Style = [
    { field: styleField('appearance'), unit: StyleUnit.number, value: [1, 0, 0, 0] },
  ]

  // a core that styles every node alike and keeps what each control is configured with
  function createCore() {
    const configured: { node: number; tint?: number }[] = []
    const cleared: number[] = []
    let nodes = 0
    const configure = (node: number, { tint }: { tint?: number }) =>
      void configured.push({ node, tint })
    return {
      configured,
      cleared,
      style: tinted(TEAL),
      extension: (name: string) => Number(name === 'css-cascade-v1'),
      begin: () => ({ commit() {}, abandon() {} }),
      applyCommit(
        _surface: number,
        words: Uint32Array,
        _payload: Uint8Array,
        results: number,
      ) {
        const reply = new Uint32Array(results)
        for (let at = 0; at < words.length; at += COMMIT_WORDS)
          if (words[at] === CommitOp.create) reply[3 + 2 * reply[0]++] = ++nodes
        return reply
      },
      computedStyle(_node: number) {
        return styleRecord(this.style)
      },
      configureInput: configure,
      configureProgress: configure,
      clearDOMControl: (node: number) => void cleared.push(node),
    }
  }

  function openForm() {
    const core = createCore()
    const root = createRuntimeRoot(
      core as unknown as Parameters<typeof createRuntimeRoot>[0],
      SURFACE as never,
    )
    root.render(
      <form>
        <input type="checkbox" defaultChecked />
        <input type="range" defaultValue={40} />
        <progress max={100} value={60} />
      </form>,
    )
    const controls = core.configured.map(({ node }) => node)
    expect(core.configured).toEqual(controls.map((node) => ({ node, tint: TEAL })))
    expect(controls.length).toBe(3)
    core.configured.length = 0
    const restyled = (...nodes: number[]) =>
      root.dispatch(
        nodes.map((node) => ({
          type: EventType.controlStyle,
          surface: SURFACE,
          node,
          timeMs: 0,
        })) as unknown as PeachEvent[],
      )
    return { core, controls, restyled }
  }

  test('a control whose tint changed is configured with the new one, and no other is', () => {
    const { core, controls, restyled } = openForm()
    const [checkbox, range, progress] = controls as [number, number, number]
    core.style = tinted(CRIMSON)
    restyled(checkbox, progress)
    expect(core.configured).toEqual([
      { node: checkbox, tint: CRIMSON },
      { node: progress, tint: CRIMSON },
    ])
    core.configured.length = 0
    restyled(checkbox, range)
    expect(core.configured).toEqual([{ node: range, tint: CRIMSON }])
  })

  test('a textarea whose line height changed is configured with the new one', () => {
    const core = createCore()
    const configured: { node: number; lineHeight?: number }[] = []
    core.style = spaced(20)
    const root = createRuntimeRoot(
      {
        ...core,
        configureInput: (node: number, { lineHeight }: { lineHeight?: number }) =>
          void configured.push({ node, lineHeight }),
        computedStyle: () => styleRecord(core.style),
      } as unknown as Parameters<typeof createRuntimeRoot>[0],
      SURFACE as never,
    )
    root.render(<textarea defaultValue="A note" />)
    const node = configured[0]?.node
    expect(configured).toEqual([{ node, lineHeight: 20 }])
    core.style = spaced(30)
    root.dispatch([
      { type: EventType.controlStyle, surface: SURFACE, node, timeMs: 0 },
    ] as unknown as PeachEvent[])
    expect(configured).toEqual([
      { node, lineHeight: 20 },
      { node, lineHeight: 30 },
    ])
  })

  test("a control the page draws from now on leaves the platform's behind", () => {
    const { core, controls, restyled } = openForm()
    const [checkbox] = controls as [number]
    core.style = drawnByThePage
    restyled(checkbox)
    expect(core.cleared).toEqual([checkbox])
    expect(core.configured).toEqual([])
    core.style = tinted(CRIMSON)
    restyled(checkbox)
    expect(core.configured).toEqual([{ node: checkbox, tint: CRIMSON }])
  })

  test('the event reaches the runtime from a record too', () => {
    const record = new DataView(new ArrayBuffer(EVENT_BYTES))
    record.setUint32(0, EventType.controlStyle, true)
    record.setUint32(4, SURFACE, true)
    record.setUint32(8, 7, true)
    const events: PeachEvent[] = []
    readEvents(record, 0, 1, events)
    expect(events.map(({ type, node }) => ({ type, node: Number(node) }))).toEqual([
      { type: EventType.controlStyle, node: 7 },
    ])
  })

  // the fields of a container record, which follow its kind and their count
  function fieldsOf(record: Uint8Array) {
    const view = new DataView(record.buffer, record.byteOffset, record.byteLength)
    return Array.from({ length: view.getUint32(4, true) }, (_field, index) =>
      view.getFloat64(8 + index * 8, true),
    )
  }

  const PURPLE = 0xff663399
  const thumb: SliderThumb = [48, 32, 24, 16, 2, PURPLE, 0xffffffff, 0.5]

  for (const [platform, configure] of Object.entries({
    Android: configureAndroidInput,
    iOS: configureInput,
  }))
    test(`${platform}'s slider leaves its track and its thumb to the page, each on its own`, () => {
      let shown: SliderParts | null
      const range = {
        node: 1,
        container: {
          core: {
            computedStyle: () => styleRecord([]),
            sliderParts: () => shown,
            configureInput: configure,
          },
          surface: 1,
        },
        dom: { tag: 'input', props: { type: 'range', value: '40' } },
      } as unknown as PeachInstance
      const ignore = () => {}
      const commit = (next: typeof shown) => {
        shown = next
        sent = []
        commitDOMInput(range, ignore, ignore, ignore, ignore, () => false)
        return sent
      }

      const changes = (from: number[], to: number[]) =>
        to.flatMap((field, index) =>
          Object.is(field, from[index]) ? [] : [[from[index], field]],
        )
      const [slider] = commit(null)
      expect(slider).toContain(40)
      expect(commit(null)).toEqual([])

      const [trackless] = commit([SliderPart.track, 0, 0, 0, 0, 0, 0, 0, 0])
      expect(changes(slider!, trackless!)).toEqual([[0, 1]])

      const both: SliderParts = [SliderPart.track | SliderPart.thumb, ...thumb]
      const [drawn] = commit(both)
      expect(drawn!.join()).toContain(thumb.join())
      expect(commit(both)).toEqual([])
      const [tracked] = commit([SliderPart.thumb, ...thumb])
      expect(changes(drawn!, tracked!)).toEqual([[1, 0]])
      expect(commit(null)).toEqual([slider!])
    })

  test("a slider's parts have the numbers the core's cascade knows them by", () => {
    const names = readFileSync(
      new URL('../../../peach-engine/native/core/style/cascade/rule_set.h', import.meta.url),
      'utf8',
    )
      .match(/enum class GeneratedPseudo[^{]*{([^}]*)}/)![1]!
      .split(',')
      .map((name) => name.trim())
    expect(names.indexOf('SliderThumb')).toBe(GeneratedPseudo.SliderThumb)
    expect(names.indexOf('SliderTrack')).toBe(GeneratedPseudo.SliderTrack)
  })

  test('`one check` takes a rule for the thumb, and names one for the track, which is not drawn', () => {
    const found: string[] = []
    const source = 'input::-webkit-slider-thumb, input::-webkit-slider-runnable-track {}'
    const selectors = Array.from(
      source.matchAll(/::([a-z-]+)/g),
      ({ index, 1: name }) => [index, 2, name] as const,
    )
    checkStylesheet(
      source,
      0,
      (_code, _position, message) => void found.push(message),
      true,
      () => [[], [], true, selectors, []],
    )
    expect(found).toEqual([
      `"::-webkit-slider-runnable-track" is unavailable in One's native CSS engine.`,
    ])
  })
})
