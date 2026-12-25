import { afterEach, expect, test } from 'bun:test'

import { PeachInstance } from '../../source/packages/one-runtime/src/web/react-client'

type Wait = { readonly run: () => void; readonly after: number }
type Effects = readonly (readonly [id: number, endTime: number, left: number])[]

const realTimeout = globalThis.setTimeout
afterEach(() => {
  globalThis.setTimeout = realTimeout
})

// an element whose core answers each question about its effects with the next of `answers`
function finishes(answers: readonly Effects[]) {
  const waits: Wait[] = []
  globalThis.setTimeout = ((run: () => void, after = 0) => {
    waits.push({ run, after })
  }) as unknown as typeof setTimeout
  let asked = 0
  const element = Object.create(PeachInstance.prototype, {
    container: {
      value: {
        core: {
          animationTimes: () => answers[Math.min(asked++, answers.length - 1)].flat(),
        },
      },
    },
    node: { value: 7 },
    children: { value: [] },
  }) as PeachInstance
  const finished: number[] = []
  element.getAnimations().forEach((animation, at) => {
    void animation.finished.then(() => finished.push(at))
  })
  return { waits, finished }
}

test('finished waits on while the effect has time left', async () => {
  const { waits, finished } = finishes([[[-1, 250, 250]], [[-1, 250, 60]], []])
  expect(waits.map((wait) => wait.after)).toEqual([250])
  waits[0].run()
  await Promise.resolve()
  expect(finished).toEqual([])
  expect(waits.map((wait) => wait.after)).toEqual([250, 60])
  waits[1].run()
  await Promise.resolve()
  expect(finished).toEqual([0])
})

test('finished does not wait for the effect that took its place', async () => {
  const { waits, finished } = finishes([[[4, 200, 200]], [[9, 300, 300]]])
  waits[0].run()
  await Promise.resolve()
  expect(finished).toEqual([0])
})

test('a paused effect and one that never ends set no timer', () => {
  const { waits } = finishes([
    [
      [-1, 250, -1],
      [-2, Infinity, Infinity],
    ],
  ])
  expect(waits).toEqual([])
})
