export type TextAreaPasteItem =
  | { kind: 'text'; text: string }
  | { kind: 'image' | 'file'; type: string; file: File }
  | { kind: 'image' | 'file'; type: string; url: string }

export type TextAreaPasteEvent = {
  readonly items: readonly TextAreaPasteItem[]
  readonly defaultPrevented: boolean
  preventDefault(): void
}

type PasteSource = {
  clipboardData?: DataTransfer
  pasteItems?: TextAreaPasteItem[]
  defaultPrevented: boolean
  preventDefault(): void
}

// Async Clipboard can expose several plain strings. DataTransfer only holds
// one string per format, so keep the original sequence for menu commands.
export const commandItems = new WeakMap<DataTransfer, TextAreaPasteItem[]>()

export function fileItem(file: File): TextAreaPasteItem {
  return {
    kind: file.type.startsWith('image/') ? 'image' : 'file',
    type: file.type,
    file,
  }
}

export function pasteItems(data: DataTransfer): TextAreaPasteItem[] {
  const command = commandItems.get(data)
  if (command) return command
  const items: TextAreaPasteItem[] = []
  for (const item of Array.from(data.items ?? [])) {
    if (item.kind === 'file') {
      const file = item.getAsFile()
      if (file) items.push(fileItem(file))
    } else if (item.type === 'text/plain') {
      items.push({ kind: 'text', text: data.getData('text/plain') })
    }
  }
  if (!data.items?.length) {
    const text = data.getData('text/plain')
    if (text) items.push({ kind: 'text', text })
    for (const file of Array.from(data.files ?? [])) items.push(fileItem(file))
  }
  return items
}

export function handlePaste(
  source: PasteSource,
  handler: (event: TextAreaPasteEvent) => void,
) {
  handler({
    items:
      source.pasteItems ?? (source.clipboardData ? pasteItems(source.clipboardData) : []),
    get defaultPrevented() {
      return source.defaultPrevented
    },
    preventDefault: () => source.preventDefault(),
  })
}
