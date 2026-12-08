type ClipboardData = Record<string, Blob | string | Promise<Blob | string>>
export type ClipboardSnapshot = Record<string, Blob>

type Pasteboard = {
  readText(): Promise<string>
  writeText(text: string): Promise<void>
  readItems(): Promise<ClipboardSnapshot[]>
  writeItems(items: ClipboardSnapshot[]): Promise<void>
}

export class ClipboardItem {
  readonly types: readonly string[]
  readonly presentationStyle: 'unspecified' | 'inline' | 'attachment'

  constructor(
    private readonly data: ClipboardData,
    options?: { presentationStyle?: 'unspecified' | 'inline' | 'attachment' },
  ) {
    this.types = Object.freeze(Object.keys(data))
    if (!this.types.length)
      throw new TypeError('Expected at least one clipboard representation.')
    this.presentationStyle = options?.presentationStyle ?? 'unspecified'
  }

  static supports(type: string) {
    return ['text/plain', 'text/html', 'image/png'].includes(String(type))
  }

  async getType(type: string): Promise<Blob> {
    const value = Object.hasOwn(this.data, type) ? await this.data[type] : undefined
    if (value === undefined)
      throw new DOMException(
        'The clipboard item does not contain this type.',
        'NotFoundError',
      )
    return typeof value === 'string' ? new Blob([value], { type }) : value
  }
}

export function installDOMClipboard(pasteboard: Pasteboard) {
  const clipboard = {
    readText: () => pasteboard.readText(),
    writeText: (text: string) => pasteboard.writeText(String(text)),
    async read() {
      return (await pasteboard.readItems()).map((item) => new ClipboardItem(item))
    },
    async write(items: readonly ClipboardItem[]) {
      const snapshot = await Promise.all(
        Array.from(items, async (item) => {
          const entries = await Promise.all(
            item.types.map(async (type) => {
              if (!ClipboardItem.supports(type))
                throw new DOMException(
                  'Unsupported clipboard representation.',
                  'NotAllowedError',
                )
              return [type, await item.getType(type)] as const
            }),
          )
          return Object.fromEntries(entries)
        }),
      )
      if (snapshot.length) await pasteboard.writeItems(snapshot)
    },
  }
  Object.defineProperty(globalThis.navigator, 'clipboard', {
    value: clipboard,
    configurable: true,
  })
  Object.defineProperty(globalThis, 'ClipboardItem', {
    value: ClipboardItem,
    configurable: true,
    writable: true,
  })
}
