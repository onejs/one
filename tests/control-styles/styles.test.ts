import { expect, test } from 'bun:test'
import { styleField } from '../../source/packages/one-runtime/src/core/style/schema'
import {
  readStyleFields,
  readStyleRecord,
  style,
  styleRecord,
} from '../../source/packages/one-runtime/src/web/client'
import { STYLE_ENTRY_BYTES } from '../../source/packages/one-runtime/src/web/coreContract'
import {
  commitDOMInput,
  type DOMInputSpec,
} from '../../source/packages/one-runtime/src/web/dom-input'
import { TextCommand } from '../../source/packages/one-runtime/src/web/dom-text'
import type { PeachInstance } from '../../source/packages/one-runtime/src/web/react-client'

const TEXT_HEADER = 16

// a font family of `length` bytes between a control's own styles
const computedStyle = (length: number) =>
  styleRecord([
    style.rgb('tintColor', 0x3366cc),
    style.number('opacity', 0.5),
    style.text('fontFamily', 'x'.repeat(length)),
    style.number('fontSize', 17),
    style.number('lineHeight', 24),
    style.rgb('color', 0x102030),
  ])

test('the fields asked for come back as the whole record gives them', () => {
  for (const length of [
    1,
    STYLE_ENTRY_BYTES - 1,
    STYLE_ENTRY_BYTES,
    STYLE_ENTRY_BYTES + 1,
  ]) {
    const record = computedStyle(length)
    const entries = readStyleRecord(record)
    expect(entries.length).toBe(6)
    for (let mask = 0; mask < 1 << entries.length; mask++) {
      const wanted = entries.filter((_entry, index) => mask & (1 << index))
      const fields = new Set(wanted.map(({ field }) => field))
      expect(readStyleFields(record, fields)).toEqual(wanted)
    }
  }
})

test('a record within a longer buffer is read from its own start', () => {
  const record = computedStyle(3)
  const buffer = new Uint8Array(record.length + STYLE_ENTRY_BYTES)
  buffer.set(record, STYLE_ENTRY_BYTES)
  const fields = new Set([styleField('fontFamily')])
  expect(readStyleFields(buffer.subarray(STYLE_ENTRY_BYTES), fields)).toEqual(
    readStyleFields(record, fields),
  )
})

test('text nobody asked for is not decoded', () => {
  const record = computedStyle(8)
  const text = 3 * STYLE_ENTRY_BYTES
  expect(record[text]).toBe('x'.charCodeAt(0))
  // no utf-8 string holds this byte
  record[text] = 0xff
  expect(() => readStyleRecord(record)).toThrow()
  const [size] = readStyleFields(record, new Set([styleField('fontSize')]))
  expect(size!.value[0]).toBe(17)
})

test('a text field takes its styles', () => {
  const specs: DOMInputSpec[] = []
  let text = new Uint8Array(TEXT_HEADER)
  const core = {
    computedStyle: () => computedStyle(12),
    cssReadState: () => 0,
    domText(_node: number, command: number, request: Uint8Array, reply: Uint8Array) {
      if (command === TextCommand.value) text = request.slice()
      reply.set(text)
      return text.length
    },
    configureInput(_node: number, spec: DOMInputSpec) {
      specs.push(spec)
    },
  }
  const field = {
    node: 1,
    container: { core, surface: 1, nativeCSS: {} },
    dom: { tag: 'input', props: { value: 'one' } },
    defaultValue: '',
    maxLength: -1,
  } as unknown as PeachInstance
  const ignore = () => {}
  commitDOMInput(field, ignore, ignore, ignore, ignore, () => false)
  expect(specs).toHaveLength(1)
  expect(specs[0]).toMatchObject({
    kind: 'text',
    value: 'one',
    tint: 0xff3366cc,
    textColor: 0xff102030,
    fontSize: 17,
  })
})
