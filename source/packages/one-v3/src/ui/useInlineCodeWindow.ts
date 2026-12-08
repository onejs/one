export type InlineCodeWindow = [
  attach: ((element: HTMLDivElement | null) => void | (() => void)) | undefined,
  range: { first: number; end: number; before: number; after: number },
]

export function useInlineCodeWindow(
  count: number,
  _offsets: number | readonly number[] | null,
): InlineCodeWindow {
  return [undefined, { first: 0, end: count, before: 0, after: 0 }]
}
