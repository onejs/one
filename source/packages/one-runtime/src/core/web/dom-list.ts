export class DOMList<T> {
  readonly [index: number]: T

  constructor(private readonly nodes: readonly T[]) {
    nodes.forEach((node, index) => {
      Object.defineProperty(this, index, { value: node, enumerable: true })
    })
  }

  get length() {
    return this.nodes.length
  }

  item(index: number) {
    return this.nodes[index >>> 0] ?? null
  }

  entries() {
    return this.nodes.entries()
  }

  keys() {
    return this.nodes.keys()
  }

  values() {
    return this.nodes.values()
  }

  forEach(
    callback: (node: T, index: number, list: DOMList<T>) => void,
    thisArg?: unknown,
  ) {
    this.nodes.forEach((node, index) => callback.call(thisArg, node, index, this))
  }

  [Symbol.iterator]() {
    return this.values()
  }
}
