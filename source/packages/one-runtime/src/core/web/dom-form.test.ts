import { expect, test } from 'bun:test'
import { validateForm, validity } from './dom-form'

// the members of a PeachInstance that dom-form reads
let nextNode = 1
const container = { nodes: new Map<number, Control>(), core: {} }
class Control {
  node = nextNode++
  container = container
  parentNode: Control | null = null
  dom: { tag: string; props: Record<string, unknown> }
  constructor(tag: string, props: Record<string, unknown> = {}, children: Control[] = []) {
    this.dom = { tag, props }
    for (const child of children) child.parentNode = this
    container.nodes.set(this.node, this)
  }
  getAttribute(name: string) {
    const value = this.dom.props[name]
    return value == null || value === false ? null : value === true ? '' : String(value)
  }
  hasAttribute(name: string) {
    return this.getAttribute(name) !== null
  }
  get id() {
    return String(this.dom.props.id ?? '')
  }
  get name() {
    return String(this.dom.props.name ?? '')
  }
  get value() {
    return String(this.dom.props.value ?? '')
  }
  get checked() {
    return !!this.dom.props.checked
  }
  get readOnly() {
    return false
  }
  focus() {}
  // controls are created in tree order
  compareDocumentPosition(other: Control) {
    return other.node > this.node ? 4 : 2
  }
}
const radio = (props: Record<string, unknown>) =>
  new Control('input', { type: 'radio', ...props })
const missing = (control: Control) => validity(control as never).valueMissing

test('every radio of a group with a required radio misses a value until one is checked', () => {
  const small = radio({ name: 'size', value: 's' })
  const medium = radio({ name: 'size', value: 'm', required: true })
  const form = new Control('form', {}, [small, medium])
  expect([missing(small), missing(medium)]).toEqual([true, true])
  expect(validateForm(small as never)).toBe(false)
  expect(validateForm(form as never)).toBe(false)
  small.dom.props.checked = true
  expect([missing(small), missing(medium)]).toEqual([false, false])
})

test('a radio group with no required radio misses nothing', () => {
  const a = radio({ name: 'color', value: 'a' })
  const b = radio({ name: 'color', value: 'b' })
  new Control('form', {}, [a, b])
  expect([missing(a), missing(b)]).toEqual([false, false])
})

test('a required radio without a name misses a value until it is checked', () => {
  const alone = radio({ value: 'x', required: true })
  const other = radio({ value: 'y' })
  new Control('form', {}, [alone, other])
  expect([missing(alone), missing(other)]).toEqual([true, false])
})

test('a button whose type is radio is not part of a radio group', () => {
  const button = new Control('button', { type: 'radio', name: 'size' })
  new Control('form', {}, [radio({ name: 'size', required: true }), button])
  expect(missing(button)).toBe(false)
})
