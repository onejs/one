import { expect, test } from 'bun:test'
import {
  commitDOMInput,
  type DOMInputSpec,
} from '../../source/packages/one-runtime/src/web/dom-input'
import {
  readDOMText,
  replaceDOMText,
  TextCommand,
  TextFlag,
  writeDOMSelection,
  writeDOMText,
} from '../../source/packages/one-runtime/src/web/dom-text'
import type { PeachInstance } from '../../source/packages/one-runtime/src/web/react-client'

const HEADER_BYTES = 16
const HEADER_UNITS = HEADER_BYTES / 2

// a core that keeps one field as the native one does, and answers every command but `clear`
// with the field as it leaves it
function createField() {
  const commands: number[] = []
  const specs: DOMInputSpec[] = []
  let field: { flags: number; start: number; end: number; units: Uint16Array } | undefined
  const core = {
    configureInput(_node: number, spec: DOMInputSpec) {
      specs.push(spec)
    },
    clearDOMControl() {},
    domText(_node: number, command: number, request: Uint8Array, reply: Uint8Array) {
      commands.push(command)
      if (command === TextCommand.clear) field = undefined
      else if (command !== TextCommand.read) {
        const copy = request.slice().buffer
        const [flags = 0, start = 0, end = 0] = new Uint32Array(copy, 0, 4)
        const units = new Uint16Array(copy, HEADER_BYTES)
        const last = units.length
        if (command === TextCommand.configure) {
          if (!field || (field.flags ^ flags) & TextFlag.selectable)
            field = { flags, start: last, end: last, units }
          field.flags = flags
        } else if (!field) return 0
        else if (command === TextCommand.value)
          field = { ...field, start: last, end: last, units }
        else if (command === TextCommand.selection) field = { ...field, start, end }
        else {
          if (start > end) return 0
          const { units: old } = field
          field.units = Uint16Array.from([
            ...old.slice(0, start),
            ...units,
            ...old.slice(end),
          ])
        }
      }
      if (!field) return 0
      const size = HEADER_BYTES + field.units.length * 2
      if (size > reply.length) return size
      const words = new Uint32Array(reply.buffer, reply.byteOffset, 4)
      words.set([field.flags, field.start, field.end, 0])
      new Uint16Array(reply.buffer, reply.byteOffset + HEADER_BYTES).set(field.units)
      return size
    },
  }
  const instance = {
    node: 1,
    container: { core, surface: 1 },
    dom: { tag: 'input', props: {} },
    defaultValue: '',
    maxLength: -1,
  } as unknown as PeachInstance
  const ignore = () => {}
  return {
    instance,
    // what a commit with these props asks of the core, and what the platform's field is given
    commit(next: Readonly<Record<string, unknown>>) {
      Object.assign(instance.dom!.props, next)
      commands.length = 0
      commitDOMInput(instance, ignore, ignore, ignore, ignore, () => false)
      const spec = specs.at(-1)!
      if (!('selection' in spec)) throw new Error(`no text field, a ${spec.kind}`)
      return {
        commands: [...commands],
        value: spec.value,
        revision: spec.selection.revision,
      }
    },
  }
}

test('a commit asks the core for the field once, and once more for another text', () => {
  const field = createField()
  const { configure, value } = TextCommand
  expect(field.commit({ value: 'one' }).commands).toEqual([configure])
  expect(field.commit({ value: 'two' }).commands).toEqual([configure, value])
  expect(field.commit({ placeholder: 'a name' }).commands).toEqual([configure])
})

test('a text comes back unit for unit', () => {
  const field = createField()
  field.commit({})
  const texts = ['', 'one', '\u{1f600}', '\ud83d', '\ude00\ud83d', '\0\uffff']
  for (const length of [1023, 1024, 1025, 0x8000 - 1, 0x8000, 0x8000 + 1, 100_000])
    texts.push('x'.repeat(length - 1) + '\u{1f600}', '\ud83d'.repeat(length))
  for (const text of texts) {
    const written = writeDOMText(field.instance, TextCommand.value, text)
    expect(written?.value === text).toBe(true)
    expect(readDOMText(field.instance)?.value === text).toBe(true)
    expect(written?.range).toEqual({
      start: text.length,
      end: text.length,
      direction: 'none',
    })
  }
})

test('a text longer than the one it is changed by comes back whole', () => {
  const field = createField()
  const text = 'x'.repeat(5000)
  field.commit({ value: text })
  replaceDOMText(field.instance, 'one', 0, 1)
  expect(readDOMText(field.instance)?.value === `one${text.slice(1)}`).toBe(true)
  expect(() => replaceDOMText(field.instance, 'two', 2, 1)).toThrow(
    'Selection start exceeds end',
  )
})

test("the selection's revision moves with the text alone", () => {
  const field = createField()
  expect(field.commit({ value: 'one' })).toMatchObject({ value: 'one', revision: 0 })
  expect(field.commit({ value: 'two' })).toMatchObject({ value: 'two', revision: 1 })
  expect(field.commit({ placeholder: 'a name' })).toMatchObject({
    value: 'two',
    revision: 1,
  })
  // an email has no selection, so the core makes its field anew
  expect(field.commit({ type: 'email', value: 'a@b.c' })).toMatchObject({
    value: 'a@b.c',
    revision: 1,
  })
  expect(field.commit({ type: 'text' })).toMatchObject({ value: 'a@b.c', revision: 0 })
})

test('a field keeps the text typed into it where the page names none', () => {
  const field = createField()
  field.commit({})
  writeDOMText(field.instance, TextCommand.value, 'typed')
  expect(field.commit({ placeholder: 'a name' })).toEqual({
    commands: [TextCommand.configure],
    value: 'typed',
    revision: 0,
  })
})

test('a selection is written once', () => {
  const field = createField()
  field.commit({ value: 'one' })
  expect(writeDOMSelection(field.instance, 1, 2)).toBe(true)
  expect(readDOMText(field.instance)?.selection).toEqual({
    start: 1,
    end: 2,
    direction: 'none',
  })
  expect(writeDOMSelection(field.instance, 1, 2)).toBe(false)
})
