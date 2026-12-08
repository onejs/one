export type MarkdownRun = {
  node: string
  image: boolean
  target: string
  alt?: string
  tap: string
}

export type MarkdownBlock = {
  index: number
  node: string
  runs: MarkdownRun[]
  task?: { node: string; tap: string }
}

export type MarkdownUpdate = {
  root: string
  end: number
  sealedSource: number
  blocks: MarkdownBlock[]
}

export type MarkdownTaskEvent = { index: number; checked: boolean; text: string }

export const MarkdownEdit = { append: 0, replaceOpen: 1, reset: 2 }
