type Chunk = { heights: Float64Array; offsets: Float64Array }

// a committed render can keep its offsets while a resize copies only changed chunks.
export class ListHeights {
  private readonly chunkSize: number

  constructor(
    readonly count: number,
    readonly estimate: number,
    private readonly chunks: readonly (Chunk | undefined)[] = [],
    private readonly starts?: Float64Array,
  ) {
    this.chunkSize = Math.max(1, Math.ceil(Math.sqrt(count)))
  }

  measuredHeight(index: number) {
    const height =
      this.chunks[Math.floor(index / this.chunkSize)]?.heights[index % this.chunkSize]
    return height === -1 ? undefined : height
  }

  offset(index: number) {
    const chunk = Math.floor(index / this.chunkSize)
    const within = index % this.chunkSize
    const start = this.starts?.[chunk] ?? chunk * this.chunkSize * this.estimate
    return start + (this.chunks[chunk]?.offsets[within] ?? within * this.estimate)
  }

  withMeasurements(measurements: ReadonlyMap<number, number>) {
    const { chunkSize, count, estimate } = this
    const updated = new Map<number, Float64Array>()
    let first = this.starts ? this.chunks.length : 0
    for (const [index, height] of measurements) {
      const chunk = Math.floor(index / chunkSize)
      const within = index % chunkSize
      let heights = updated.get(chunk)
      const before = heights ?? this.chunks[chunk]?.heights
      if (before?.[within] === height) continue
      if (!heights) {
        heights =
          before?.slice() ??
          new Float64Array(Math.min(chunkSize, count - chunk * chunkSize)).fill(-1)
        updated.set(chunk, heights)
        first = Math.min(first, chunk)
      }
      heights[within] = height
    }
    if (!updated.size) return this

    const chunks = this.chunks.slice()
    for (const [chunk, heights] of updated) {
      const offsets = new Float64Array(heights.length + 1)
      for (let i = 0; i < heights.length; i++) {
        const height = heights[i]!
        offsets[i + 1] = offsets[i]! + (height === -1 ? estimate : height)
      }
      chunks[chunk] = { heights, offsets }
    }
    const starts =
      this.starts?.slice() ?? new Float64Array(Math.ceil(count / chunkSize) + 1)
    for (let chunk = first; chunk < starts.length - 1; chunk++) {
      const length = Math.min(chunkSize, count - chunk * chunkSize)
      starts[chunk + 1] =
        starts[chunk]! + (chunks[chunk]?.offsets[length] ?? length * estimate)
    }
    return new ListHeights(count, estimate, chunks, starts)
  }

  forEachChanged(
    previous: ListHeights | undefined,
    visit: (index: number, height: number, before: number | undefined) => void,
  ) {
    if (previous === this) return
    for (let chunk = 0; chunk < this.chunks.length; chunk++) {
      const heights = this.chunks[chunk]?.heights
      const before = previous?.chunks[chunk]?.heights
      if (!heights || heights === before) continue
      for (let i = 0; i < heights.length; i++) {
        const height = heights[i]!
        const old = before?.[i]
        if (height !== -1 && height !== old) {
          visit(chunk * this.chunkSize + i, height, old === -1 ? undefined : old)
        }
      }
    }
  }
}
