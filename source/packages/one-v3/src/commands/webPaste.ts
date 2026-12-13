import { commandItems, fileItem, type TextAreaPasteItem } from '../ui/paste'

async function readItems(
  clipboard: Clipboard,
  rich: boolean,
): Promise<TextAreaPasteItem[]> {
  if (rich && clipboard.read) {
    try {
      const items: TextAreaPasteItem[] = []
      for (const entry of await clipboard.read()) {
        // Types are alternative representations of one clipboard item.
        const plain = entry.types.find((type) => /^text\/plain(?:;|$)/i.test(type))
        const type =
          plain ??
          entry.types.find((type) => type.startsWith('image/')) ??
          entry.types.find((type) => !type.startsWith('text/'))
        if (!type) continue
        const blob = await entry.getType(type)
        if (type === plain) items.push({ kind: 'text', text: await blob.text() })
        else
          items.push(
            fileItem(
              blob instanceof File ? blob : new File([blob], 'clipboard', { type }),
            ),
          )
      }
      if (items.length) return items
    } catch {
      // Some browsers allow only plain text reads.
    }
  }
  const text = await clipboard.readText()
  return text ? [{ kind: 'text', text }] : []
}

export async function pasteFromMenu(
  clipboard: Clipboard,
  target: HTMLElement,
  editable: () => boolean,
) {
  let items: TextAreaPasteItem[]
  try {
    items = await readItems(clipboard, target.tagName === 'TEXTAREA')
  } catch {
    return
  }
  if (!items.length || !editable()) return
  const data = new DataTransfer()
  const strings: string[] = []
  for (const item of items) {
    if (item.kind === 'text') {
      strings.push(item.text)
      data.setData('text/plain', strings.join('\n'))
    } else if ('file' in item) data.items.add(item.file)
  }
  commandItems.set(data, items)
  const event = new ClipboardEvent('paste', {
    clipboardData: data,
    bubbles: true,
    cancelable: true,
    composed: true,
  })
  const text = strings.join('\n')
  if (!target.dispatchEvent(event) || !text || !editable()) return
  target.focus({ preventScroll: true })
  document.execCommand('insertText', false, text)
}
