export type TextAreaPasteItem =
  | { kind: 'text'; text: string }
  | { kind: 'image' | 'file'; type: string; file: File }
  | { kind: 'image' | 'file'; type: string; url: string }

export type TextAreaPasteEvent = {
  readonly items: readonly TextAreaPasteItem[]
  readonly defaultPrevented: boolean
  preventDefault(): void
}
