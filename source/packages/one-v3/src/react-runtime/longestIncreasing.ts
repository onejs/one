export function longestIncreasing(values: readonly number[]): Uint8Array {
  const tails: number[] = []
  const before = new Int32Array(values.length)
  for (let i = 0; i < values.length; i++) {
    let low = 0
    let high = tails.length
    while (low < high) {
      const middle = (low + high) >> 1
      if (values[tails[middle]!]! < values[i]!) low = middle + 1
      else high = middle
    }
    before[i] = low > 0 ? tails[low - 1]! : -1
    tails[low] = i
  }
  const kept = new Uint8Array(values.length)
  for (let i = tails.length ? tails[tails.length - 1]! : -1; i >= 0; i = before[i]!)
    kept[i] = 1
  return kept
}
