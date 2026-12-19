import { expect, test } from 'bun:test'
import { ElementAttributes } from './dom-attributes'

class Probe extends ElementAttributes {
  dom = { tag: 'div', props: {} }
  node = 1
  container = {} as never
  id = ''
  tagName = 'DIV'
  changes: string[] = []
  protected attributesWritten(name: string) {
    this.changes.push(name)
  }
}

test('hidden reflection follows the attribute and reports changes', () => {
  const el = new Probe()
  expect(el.hidden).toBe(false)
  el.hidden = true
  expect(el.getAttribute('hidden')).toBe('')
  expect(el.hidden).toBe(true)
  el.hidden = false
  expect(el.hasAttribute('hidden')).toBe(false)
  expect(el.hidden).toBe(false)
  expect(el.changes).toEqual(['hidden', 'hidden'])
})
