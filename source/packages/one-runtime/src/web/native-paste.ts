import { posixSeparators } from '@one/host-paths'
// a native paste's clipboardData: the pasted items in the platform's order, read
// through the DOM's DataTransfer methods
export type NativeClipboardItem = {
  readonly kind: 'string' | 'file'
  readonly type: string
  getAsFile(): File | null
  getAsString(callback: ((text: string) => void) | null): void
}

export type NativeClipboardData = {
  readonly types: readonly string[]
  readonly files: readonly File[]
  readonly items: readonly NativeClipboardItem[]
  getData(format: string): string
}

type Entry =
  | { kind: 'string'; type: string; text: string }
  | { kind: 'file'; type: string; file: File }

// the host reports text, a file path, or an image's base64 bytes for each item
function entry(item: unknown): Entry | undefined {
  if (typeof item !== 'object' || item === null) return
  const field = (key: string) => {
    const value: unknown = Reflect.get(item, key)
    return typeof value === 'string' ? value : undefined
  }
  const text = field('text')
  if (field('kind') === 'text' && text !== undefined)
    return { kind: 'string', type: 'text/plain', text }
  if (field('kind') !== 'file') return
  const path = field('path')
  const data = field('data')
  // a pasted file stays on disk until the app reads it
  const source = path
    ? Bun.file(path)
    : data
      ? Uint8Array.from(atob(data), (c) => c.charCodeAt(0))
      : undefined
  if (!source) return
  const type = field('type') || (source instanceof Uint8Array ? '' : source.type)
  const name = path
    ? posixSeparators(path).replace(/^.*\//, '')
    : `image.${type.split('/')[1] ?? 'png'}`
  return { kind: 'file', type, file: new File([source], name, { type }) }
}

export function nativeClipboardData(items: readonly unknown[]): NativeClipboardData {
  const entries = items.map(entry).filter((each) => each !== undefined)
  const text = entries.find((each) => each.kind === 'string')?.text ?? ''
  return {
    types: [
      ...new Set(entries.map((each) => (each.kind === 'file' ? 'Files' : each.type))),
    ],
    files: entries.flatMap((each) => (each.kind === 'file' ? [each.file] : [])),
    items: entries.map((each) => ({
      kind: each.kind,
      type: each.type,
      getAsFile: () => (each.kind === 'file' ? each.file : null),
      getAsString(callback: ((text: string) => void) | null) {
        if (each.kind === 'string' && callback) queueMicrotask(() => callback(each.text))
      },
    })),
    // formats match ASCII case-insensitively, so getData('Text') reads the text too
    getData(format: string) {
      const type = String(format).toLowerCase()
      return type === 'text/plain' || type === 'text' ? text : ''
    },
  }
}
