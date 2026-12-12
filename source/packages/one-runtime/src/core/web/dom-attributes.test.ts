import { expect, test } from 'bun:test'
import { ElementAttributes } from './dom-attributes'
class Probe extends ElementAttributes {
  dom = { tag: 'div', props: {} }
  node = 1
  container = {} as never
  id = ''
  tagName = 'DIV'
  changes: string[] = []
  protected attributesWritten(name: string) { this.changes.push(name) }
}
test('inert reflection follows the attribute and reports changes', () => {
  const el = new Probe()
  expect(el.inert).toBe(false)
  el.inert = true
  expect(el.hasAttribute('inert')).toBe(true)
  expect(el.inert).toBe(true)
  el.inert = false
  expect(el.hasAttribute('inert')).toBe(false)
  expect(el.inert).toBe(false)
  expect(el.changes).toEqual(['inert', 'inert'])
})
