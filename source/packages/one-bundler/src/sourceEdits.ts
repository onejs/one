import { SourceMapWriter } from './sourceMapEncoding'

type Chunk = {
  start: number
  end: number
  original: string
  content: string
  intro: string
  outro: string
  edited: boolean
  previous: Chunk | null
  next: Chunk | null
}

type MapOptions = {
  source?: string
  includeContent?: boolean
  hires?: boolean | 'boundary'
}

function chunkOf(start: number, end: number, text: string): Chunk {
  return {
    start,
    end,
    original: text,
    content: text,
    intro: '',
    outro: '',
    edited: false,
    previous: null,
    next: null,
  }
}

// text edits over one source, addressed by positions in the original text and applied in call
// order. appendLeft/prependLeft attach to the text that ends at the position, appendRight/
// prependRight to the text that starts there; overwriting or removing a range drops what was
// attached to it. the map is exact outside the edited ranges.
export class SourceEdits {
  private first: Chunk
  private last: Chunk
  private searched: Chunk
  private byStart = new Map<number, Chunk>()
  private byEnd = new Map<number, Chunk>()
  private intro = ''
  private outro = ''

  constructor(readonly original: string) {
    this.first = this.last = this.searched = chunkOf(0, original.length, original)
    this.byStart.set(0, this.first)
    this.byEnd.set(original.length, this.first)
  }

  hasChanged() {
    return this.original !== this.toString()
  }

  private split(index: number) {
    if (this.byStart.has(index) || this.byEnd.has(index)) return
    let chunk: Chunk | undefined = this.searched
    let previous = chunk
    const forward = index > chunk.end
    while (chunk) {
      if (chunk.start < index && index < chunk.end) return this.splitChunk(chunk, index)
      chunk = forward ? this.byStart.get(chunk.end) : this.byEnd.get(chunk.start)
      if (chunk === previous) return
      if (chunk) previous = chunk
    }
  }

  private splitChunk(chunk: Chunk, index: number) {
    if (chunk.edited && chunk.content.length)
      throw new Error(`cannot split an edited range at ${index} ("${chunk.original}")`)
    const cut = index - chunk.start
    const after = chunkOf(index, chunk.end, chunk.original.slice(cut))
    after.outro = chunk.outro
    chunk.outro = ''
    chunk.original = chunk.original.slice(0, cut)
    chunk.end = index
    if (chunk.edited) {
      after.edited = true
      after.content = ''
      after.outro = ''
      chunk.content = ''
    } else chunk.content = chunk.original
    after.next = chunk.next
    if (after.next) after.next.previous = after
    after.previous = chunk
    chunk.next = after
    this.byEnd.set(index, chunk)
    this.byStart.set(index, after)
    this.byEnd.set(after.end, after)
    if (chunk === this.last) this.last = after
    this.searched = chunk
  }

  private insert(
    index: number,
    content: string,
    side: 'left' | 'right',
    prepend: boolean,
  ) {
    this.split(index)
    const chunk = side === 'left' ? this.byEnd.get(index) : this.byStart.get(index)
    if (!chunk) {
      if (side === 'left')
        this.intro = prepend ? content + this.intro : this.intro + content
      else this.outro = prepend ? content + this.outro : this.outro + content
      return this
    }
    const key = side === 'left' ? 'outro' : 'intro'
    chunk[key] = prepend ? content + chunk[key] : chunk[key] + content
    return this
  }

  appendLeft(index: number, content: string) {
    return this.insert(index, content, 'left', false)
  }

  appendRight(index: number, content: string) {
    return this.insert(index, content, 'right', false)
  }

  prependLeft(index: number, content: string) {
    return this.insert(index, content, 'left', true)
  }

  prependRight(index: number, content: string) {
    return this.insert(index, content, 'right', true)
  }

  append(content: string) {
    this.outro += content
    return this
  }

  prepend(content: string) {
    this.intro = content + this.intro
    return this
  }

  overwrite(
    start: number,
    end: number,
    content: string,
    options?: { contentOnly?: boolean },
  ) {
    if (end > this.original.length) throw new Error('end is out of bounds')
    if (start === end)
      throw new Error(
        'cannot overwrite a zero-length range; use appendLeft or prependRight',
      )
    this.split(start)
    this.split(end)
    const first = this.byStart.get(start)
    const last = this.byEnd.get(end)!
    if (first) {
      for (let chunk = first; chunk !== last; ) {
        if (chunk.next !== this.byStart.get(chunk.end))
          throw new Error('cannot overwrite across a split point')
        chunk = chunk.next!
        chunk.content = ''
        chunk.intro = chunk.outro = ''
        chunk.edited = true
      }
      first.content = content
      if (!options?.contentOnly) first.intro = first.outro = ''
      first.edited = true
    } else {
      // an edit at the very end of the text
      const added = chunkOf(start, end, '')
      added.content = content
      added.edited = true
      last.next = added
      added.previous = last
    }
    return this
  }

  remove(start: number, end: number) {
    if (start === end) return this
    if (start < 0 || end > this.original.length) throw new Error('range is out of bounds')
    if (start > end) throw new Error('end must be greater than start')
    this.split(start)
    this.split(end)
    let chunk = this.byStart.get(start)
    while (chunk) {
      chunk.intro = chunk.outro = chunk.content = ''
      chunk.edited = true
      chunk = end > chunk.end ? this.byStart.get(chunk.end) : undefined
    }
    return this
  }

  move(start: number, end: number, index: number) {
    if (index >= start && index <= end)
      throw new Error('cannot move a selection inside itself')
    this.split(start)
    this.split(end)
    this.split(index)
    const first = this.byStart.get(start)!
    const last = this.byEnd.get(end)!
    const oldLeft = first.previous
    const oldRight = last.next
    const newRight = this.byStart.get(index)
    if (!newRight && last === this.last) return this
    const newLeft = newRight ? newRight.previous : this.last
    if (oldLeft) oldLeft.next = oldRight
    if (oldRight) oldRight.previous = oldLeft
    if (newLeft) newLeft.next = first
    if (newRight) newRight.previous = last
    if (!first.previous) this.first = last.next!
    if (!last.next) {
      this.last = first.previous!
      this.last.next = null
    }
    first.previous = newLeft
    last.next = newRight ?? null
    if (!newLeft) this.first = first
    if (!newRight) this.last = last
    return this
  }

  // the edited text between two original positions, neither inside an overwritten range
  slice(start = 0, end = this.original.length) {
    let result = ''
    let chunk: Chunk | null = this.first
    while (chunk && (chunk.start > start || chunk.end <= start)) {
      if (chunk.start < end && chunk.end >= end) return result
      chunk = chunk.next
    }
    if (chunk?.edited && chunk.start !== start)
      throw new Error(`cannot slice from replaced character ${start}`)
    const startChunk = chunk
    while (chunk) {
      if (chunk.intro && (startChunk !== chunk || chunk.start === start))
        result += chunk.intro
      const containsEnd = chunk.start < end && chunk.end >= end
      if (containsEnd && chunk.edited && chunk.end !== end)
        throw new Error(`cannot slice to replaced character ${end}`)
      const from = startChunk === chunk ? start - chunk.start : 0
      const to = containsEnd
        ? chunk.content.length + end - chunk.end
        : chunk.content.length
      result += chunk.content.slice(from, to)
      if (chunk.outro && (!containsEnd || chunk.end === end)) result += chunk.outro
      if (containsEnd) break
      chunk = chunk.next
    }
    return result
  }

  toString() {
    let output = this.intro
    for (let chunk: Chunk | null = this.first; chunk; chunk = chunk.next)
      output += chunk.intro + chunk.content + chunk.outro
    return output + this.outro
  }

  // version 3 map from the edited text to `source`. hires maps every character, 'boundary' every
  // word start and non-word character, and the default only the first character of each line.
  generateMap(options: MapOptions = {}) {
    const lineStarts = [0]
    for (let index = 0; index < this.original.length; index++)
      if (this.original.charCodeAt(index) === 10) lineStarts.push(index + 1)
    const writer = new SourceMapWriter()
    let line = 0
    let column = 0
    const advance = (text: string) => {
      if (!text) return
      const parts = text.split('\n')
      line += parts.length - 1
      if (parts.length > 1) column = 0
      column += parts.at(-1)!.length
    }
    let originalLine = 0
    const locate = (offset: number) => {
      let low = 0
      let high = lineStarts.length - 1
      while (low < high) {
        const mid = (low + high + 1) >> 1
        if (lineStarts[mid]! <= offset) low = mid
        else high = mid - 1
      }
      originalLine = low
      return offset - lineStarts[low]!
    }
    const hires = options.hires
    advance(this.intro)
    for (let chunk: Chunk | null = this.first; chunk; chunk = chunk.next) {
      advance(chunk.intro)
      let originalColumn = locate(chunk.start)
      if (chunk.edited) {
        const content = chunk.content
        if (content.length) {
          // one segment per line of the replacement, all pointing at the start of the range
          let from = 0
          for (
            let newline = content.indexOf('\n');
            newline >= 0 && content.length - 1 > newline;
            newline = content.indexOf('\n', newline + 1)
          ) {
            writer.add(line, column, 0, originalLine, originalColumn)
            line++
            column = 0
            from = newline + 1
          }
          writer.add(line, column, 0, originalLine, originalColumn)
          advance(content.slice(from))
        }
      } else {
        let inWord = false
        for (let offset = chunk.start; offset < chunk.end; ) {
          const code = this.original.charCodeAt(offset)
          if (code === 10) {
            offset++
            originalLine++
            originalColumn = 0
            line++
            column = 0
            inWord = false
          } else if (hires === 'boundary') {
            const lowerCode = code | 32
            const letter = lowerCode >= 97 && lowerCode <= 122
            const digit = code >= 48 && code <= 57
            const word = letter || digit || code === 95
            if (!word || !inWord)
              writer.add(line, column, 0, originalLine, originalColumn)
            inWord = word
            offset++
            originalColumn++
            column++
          } else {
            const nextLine = lineStarts[originalLine + 1]
            const end =
              nextLine === undefined ? chunk.end : Math.min(nextLine - 1, chunk.end)
            const length = end - offset
            writer.add(line, column, 0, originalLine, originalColumn)
            if (hires && length > 1) writer.advanceColumns(length - 1)
            originalColumn += length
            column += length
            offset = end
          }
        }
      }
      advance(chunk.outro)
    }
    advance(this.outro)
    const map = {
      version: 3,
      sources: [options.source ?? ''],
      ...(options.includeContent ? { sourcesContent: [this.original] } : {}),
      names: new Array<string>(),
      mappings: writer.finish(line),
    }
    return Object.assign(map, { toString: () => JSON.stringify(map) })
  }
}

// replaces [start, end) while keeping text inserted beside it; an empty range is an insertion
export function editRange(edits: SourceEdits, start: number, end: number, text: string) {
  if (start === end) edits.appendLeft(start, text)
  else edits.overwrite(start, end, text, { contentOnly: true })
}
