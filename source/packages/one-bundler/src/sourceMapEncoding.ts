const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'

export const vlqDigits = new Int8Array(128).fill(-1)
for (let index = 0; index < alphabet.length; index++) {
  vlqDigits[alphabet.charCodeAt(index)] = index
}

function vlq(value: number) {
  let remaining = value < 0 ? -value * 2 + 1 : value * 2
  let text = ''
  while (remaining > 31) {
    text += alphabet[(remaining % 32) + 32]
    remaining = Math.floor(remaining / 32)
  }
  return text + alphabet[remaining]
}

export class SourceMapWriter {
  private mappings = ''
  private line = 0
  private column = 0
  private source = 0
  private originalLine = 0
  private originalColumn = 0
  private name = 0
  private wroteSegment = false

  add(
    line: number,
    column: number,
    source?: number,
    originalLine = 0,
    originalColumn = 0,
    name?: number,
  ) {
    if (line !== this.line) {
      this.mappings += ';'.repeat(line - this.line)
      this.line = line
      this.column = 0
      this.wroteSegment = false
    }
    if (this.wroteSegment) this.mappings += ','
    this.wroteSegment = true
    this.mappings += vlq(column - this.column)
    this.column = column
    if (source === undefined) return
    this.mappings +=
      vlq(source - this.source) +
      vlq(originalLine - this.originalLine) +
      vlq(originalColumn - this.originalColumn)
    this.source = source
    this.originalLine = originalLine
    this.originalColumn = originalColumn
    if (name !== undefined) {
      this.mappings += vlq(name - this.name)
      this.name = name
    }
  }

  advanceColumns(count: number) {
    // each segment advances the generated and original columns by one
    this.mappings += ',CAAC'.repeat(count)
    this.column += count
    this.originalColumn += count
  }

  finish(lastLine = this.line) {
    return this.mappings + ';'.repeat(Math.max(0, lastLine - this.line))
  }
}
