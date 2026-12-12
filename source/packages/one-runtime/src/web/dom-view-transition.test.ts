import { expect, test } from 'bun:test'
import { createPeachDocument } from './dom-view-transition'

test('each owner document queries only its own root', () => {
  const first = { id: 'first' }
  const second = { id: 'second' }
  const make = (node: typeof first) => createPeachDocument(
    () => 0,
    (update) => update(),
    () => {},
    {} as never,
    (selector) => selector === '[role="status"]' ? [node as never] : [],
  ).document
  const left = make(first)
  const right = make(second)
  expect(left.querySelector('[role="status"]')).toBe(first)
  expect(Array.from(left.querySelectorAll('[role="status"]'))).toEqual([first])
  expect(Array.from(right.querySelectorAll('[role="status"]'))).toEqual([second])
  expect(left.querySelector('missing')).toBeNull()
})
