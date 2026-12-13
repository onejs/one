import { expect, test } from 'bun:test'
import { handlePaste, pasteItems } from '../../source/packages/one-v3/src/ui/paste'
import { pasteFromMenu } from '../../source/packages/one-v3/src/commands/webPaste'
import {
  configureDesktopInput,
  clearDesktopInput,
} from '../../source/packages/one-runtime/src/core/native/desktop-input'

import {
  configureAndroidInput,
  clearAndroidInput,
} from '../../source/packages/one-runtime/src/core/android/dom-input'

const image = new File([], 'image.png', { type: 'image/png' })
const file = new File([], 'report.pdf', { type: 'application/pdf' })

test('event snapshot follows browser order and skips alternate markup', () => {
  const data = {
    items: [
      { kind: 'file', getAsFile: () => image },
      { kind: 'string', type: 'text/html' },
      { kind: 'string', type: 'text/plain' },
      { kind: 'file', getAsFile: () => null },
      { kind: 'file', getAsFile: () => file },
    ],
    getData: () => 'hello',
    files: [image, file],
  } as unknown as DataTransfer
  expect(pasteItems(data)).toEqual([
    { kind: 'image', type: image.type, file: image },
    { kind: 'text', text: 'hello' },
    { kind: 'file', type: file.type, file },
  ])
})

for (const [platform, configure, clear] of [
  ['desktop', configureDesktopInput, clearDesktopInput],
  ['android', configureAndroidInput, clearAndroidInput],
] as const) {
  test(platform + ' callback returns the synchronous decision and detaches', () => {
    const previous = globalThis.__peachCall
    let canceled = false
    const items = [
      { kind: 'file', url: 'file:///a', type: 'text/uri-list' },
      { kind: 'text', text: 'a' },
    ]
    try {
      globalThis.__peachCall = (op, __, json) => {
        if (op !== 'textInput') return
        expect(JSON.parse(json).inspectPaste).toBe(true)
      }
      const noop = () => {}
      configure(
        42,
        { kind: 'textarea', inspectPaste: true, focus: {}, selection: {} } as any,
        '',
        noop,
        noop,
        noop,
        noop,
        (snapshot) => {
          const source = {
            pasteItems: snapshot as any,
            defaultPrevented: false,
            preventDefault() {
              this.defaultPrevented = true
            },
          }
          handlePaste(source, (event) => {
            expect(event.items).toEqual(items)
            if (canceled) event.preventDefault()
            expect(event.defaultPrevented).toBe(canceled)
          })
          return source.defaultPrevented
        },
      )
      const send = () =>
        globalThis.peachTextInputEvent('42', 'paste', JSON.stringify({ items }))
      expect(send()).toBe(false)
      canceled = true
      expect(send()).toBe(true)
      clear(42)
      expect(send()).toBeUndefined()
    } finally {
      clear(42)
      globalThis.__peachCall = previous
    }
  })
}

test('menu dispatches once, preserves repeated strings, respects cancellation and falls back to text', async () => {
  const original = new Map(
    ['DataTransfer', 'ClipboardEvent', 'document'].map(
      (key) => [key, Object.getOwnPropertyDescriptor(globalThis, key)] as const,
    ),
  )
  const inserted: string[] = []
  const events: string[][] = []
  let cancel = true
  const target = {
    tagName: 'TEXTAREA',
    focus() {},
    dispatchEvent(event: ClipboardEvent) {
      handlePaste(event, (e) => {
        events.push(e.items.map((i) => (i.kind === 'text' ? i.text : i.kind)))
        if (cancel) e.preventDefault()
      })
      return !event.defaultPrevented
    },
  } as unknown as HTMLElement
  try {
    Object.assign(globalThis, {
      DataTransfer: class {
        items = { add() {} }
        setData() {}
      },
      ClipboardEvent: class extends Event {
        clipboardData: DataTransfer
        constructor(name: string, init: ClipboardEventInit) {
          super(name, init)
          this.clipboardData = init.clipboardData!
        }
      },
      document: {
        execCommand: (_: string, __: boolean, value: string) => inserted.push(value),
      },
    })
    const text = (value: string) => new Blob([value], { type: 'text/plain' })
    const clipboard = {
      read: async () =>
        [text('a'), image, text('b'), file].map((blob) => ({
          types: [blob.type],
          getType: async () => blob,
        })),
      readText: async () => 'fallback',
    } as unknown as Clipboard
    await pasteFromMenu(clipboard, target, () => true)
    expect(events).toEqual([['a', 'image', 'b', 'file']])
    expect(inserted).toEqual([])
    cancel = false
    await pasteFromMenu(clipboard, target, () => true)
    await pasteFromMenu({ readText: clipboard.readText } as Clipboard, target, () => true)
    await pasteFromMenu(clipboard, target, () => false)
    expect(events.length).toBe(3)
    expect(inserted).toEqual(['a\nb', 'fallback'])
  } finally {
    for (const [key, desc] of original) {
      if (desc) Object.defineProperty(globalThis, key, desc)
      else Reflect.deleteProperty(globalThis, key)
    }
  }
})
