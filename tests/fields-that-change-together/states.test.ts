import { expect, test } from 'bun:test'
import { pseudoStates } from '../../source/packages/one-runtime/src/core/web/pcssContract'
import {
  commitDOMInput,
  commitDOMInputs,
  writeDOMInput,
} from '../../source/packages/one-runtime/src/web/dom-input'
import {
  batchDOMStates,
  setDOMState,
} from '../../source/packages/one-runtime/src/web/dom-state'
import { TextCommand } from '../../source/packages/one-runtime/src/web/dom-text'
import type { PeachInstance } from '../../source/packages/one-runtime/src/web/react-client'

const PLACEHOLDER_SHOWN = 1 << pseudoStates.indexOf('placeholder-shown')
const CHECKED = 1 << pseudoStates.indexOf('checked')
const SURFACE = 7
const TEXT_HEADER = 16

// a core that lays the page out as the native one does: at once for a state set outside a
// transaction, and once at its end for all of those set within one
function createCore() {
  const states = new Map<number, number>()
  const texts = new Map<number, Uint8Array>()
  const core = {
    layouts: 0,
    open: false,
    begin(surface: number) {
      expect(surface).toBe(SURFACE)
      expect(core.open).toBe(false)
      core.open = true
      return {
        commit() {
          core.open = false
          core.layouts++
        },
        abandon() {
          core.open = false
        },
      }
    },
    cssState(surface: number, node: number, set: number, clear: number) {
      expect(surface).toBe(SURFACE)
      states.set(node, ((states.get(node) ?? 0) | set) & ~clear)
      if (!core.open) core.layouts++
    },
    cssReadState: (node: number) => states.get(node) ?? 0,
    // every command answers with the text it leaves the field
    domText(node: number, command: number, request: Uint8Array, reply: Uint8Array) {
      const configures = command === TextCommand.configure && !texts.has(node)
      if (configures || command === TextCommand.value)
        texts.set(node, request.slice(TEXT_HEADER))
      const text = texts.get(node)
      if (!text) return 0
      const length = TEXT_HEADER + text.length
      if (length <= reply.length) reply.set(text, TEXT_HEADER)
      return length
    },
    configureInput() {},
  }
  return core
}

function createForm(count: number, props: Readonly<Record<string, unknown>>) {
  const core = createCore()
  const container = {
    core,
    surface: SURFACE,
    nativeCSS: {},
    nodes: new Map<number, PeachInstance>(),
  } as unknown as PeachInstance['container']
  const fields = Array.from({ length: count }, (_, index) => {
    const field = {
      node: index + 1,
      container,
      dom: { tag: 'input', props: { ...props } },
      defaultValue: '',
      maxLength: -1,
    } as unknown as PeachInstance
    container.nodes.set(field.node, field)
    return field
  })
  return { core, container, fields }
}

const ignore = () => {}
const configure = (field: PeachInstance) =>
  commitDOMInput(field, ignore, ignore, ignore, ignore, () => false)
const commit = (
  container: PeachInstance['container'],
  fields: readonly PeachInstance[],
  value: string,
) =>
  commitDOMInputs(container, configure, (named) => {
    for (const field of fields) {
      field.dom!.props.value = value
      named(field)
    }
  })

test('fields whose placeholders come or go in one commit cost one layout', () => {
  const { core, container, fields } = createForm(80, { placeholder: '0.00' })
  for (const value of ['', '1,234.56', '', '7']) {
    const before = core.layouts
    commit(container, fields, value)
    expect(core.layouts - before).toBe(1)
    for (const { node } of fields)
      expect(core.cssReadState(node)).toBe(value === '' ? PLACEHOLDER_SHOWN : 0)
  }
})

test('a commit that turns no placeholder costs no layout', () => {
  const { core, container, fields } = createForm(80, { placeholder: '0.00' })
  commit(container, fields, '1')
  const before = core.layouts
  commit(container, fields, '2')
  expect(core.layouts).toBe(before)
})

test('checkboxes checked together are styled before any of them is configured', () => {
  const { core, container, fields } = createForm(80, { type: 'checkbox' })
  const before = core.layouts
  const configured: number[] = []
  commitDOMInputs(
    container,
    (field) => {
      expect(core.layouts - before).toBe(1)
      configured.push(core.cssReadState(field.node))
    },
    (named) => {
      for (const field of fields) writeDOMInput(field, true, () => named(field))
    },
  )
  expect(core.layouts - before).toBe(1)
  expect(configured).toEqual(fields.map(() => CHECKED))
})

test('a state that changes alone reaches the core at once', () => {
  const { core, container } = createForm(1, {})
  setDOMState(container, 1, CHECKED, true)
  expect(core.cssReadState(1)).toBe(CHECKED)
  setDOMState(container, 1, CHECKED, false)
  expect(core.cssReadState(1)).toBe(0)
})

test('a commit within a commit settles its own states first', () => {
  const { core, container } = createForm(2, {})
  batchDOMStates(container, () => {
    setDOMState(container, 1, CHECKED, true)
    batchDOMStates(container, () => setDOMState(container, 2, CHECKED, true))
    expect([1, 2].map(core.cssReadState)).toEqual([0, CHECKED])
  })
  expect([1, 2].map(core.cssReadState)).toEqual([CHECKED, CHECKED])
  expect(core.layouts).toBe(2)
})

test('a field released on the way is passed over', () => {
  const { core, container } = createForm(2, {})
  batchDOMStates(container, () => {
    setDOMState(container, 1, CHECKED, true)
    setDOMState(container, 2, CHECKED, true)
    container.nodes.delete(1)
  })
  expect([1, 2].map(core.cssReadState)).toEqual([0, CHECKED])
})

test('a commit that throws leaves the core what it had set', () => {
  const { core, container } = createForm(1, {})
  expect(() =>
    batchDOMStates(container, () => {
      setDOMState(container, 1, CHECKED, true)
      throw new Error('a handler failed')
    }),
  ).toThrow('a handler failed')
  expect(core.cssReadState(1)).toBe(CHECKED)
  expect(core.open).toBe(false)
  setDOMState(container, 1, CHECKED, false)
  expect(core.cssReadState(1)).toBe(0)
})
