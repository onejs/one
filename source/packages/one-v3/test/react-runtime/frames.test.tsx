import { afterEach, expect, test } from 'bun:test'
import {
  memo,
  useEffect,
  useLayoutEffect,
  useState,
  useSyncExternalStore,
  type ReactNode,
} from 'react'
import { renderWithFrame } from '@one/runtime/core/native/runtime-scheduler'
import { createRenderer } from '../../src/react-runtime/reconciler'
import { memoryContainer, memoryHost, textContent } from './memory'
import type { Work } from '../../src/react-runtime/hostContract'

const { requestAnimationFrame: hostAnimationFrame } = globalThis
afterEach(() => {
  globalThis.requestAnimationFrame = hostAnimationFrame
  globalThis.__peachFrameTakesUpdates = undefined
})

const promisesSettled = () => Bun.sleep(0)

// a page on a native host, whose frames go as `tests/frame-updates` finds the host loop's: the frame
// callbacks and their promises, a task of react's and its promises, the drawing, react's other tasks.
// `turn` is what a task may render before it yields, and `full` leaves no time for the other tasks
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

// a step in each animation frame, whatever has become of the last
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

// a store that changes in each animation frame, and what reads it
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
  // a turn holds a third of the page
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
