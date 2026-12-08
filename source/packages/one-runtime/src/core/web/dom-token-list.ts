const asciiWhitespace = /[\t\n\f\r ]/

export class DOMTokenList {
  readonly [index: number]: string

  constructor(
    private readonly read: () => string | null,
    private readonly write: (value: string) => void,
  ) {
    return new Proxy(this, {
      get(target, key, receiver) {
        if (typeof key === 'string' && /^(0|[1-9]\d*)$/.test(key))
          return target.item(Number(key)) ?? undefined
        return Reflect.get(target, key, receiver)
      },
    })
  }

  private tokens() {
    return [...new Set(this.value.split(/[\t\n\f\r ]+/).filter(Boolean))]
  }

  private update(tokens: Set<string>) {
    if (tokens.size || this.read() !== null) this.write([...tokens].join(' '))
  }

  private validate(token: string) {
    if (!token) throw new DOMException('The token must not be empty.', 'SyntaxError')
    if (asciiWhitespace.test(token))
      throw new DOMException(
        'The token must not contain whitespace.',
        'InvalidCharacterError',
      )
  }

  get value() {
    return this.read() ?? ''
  }

  set value(value: string) {
    this.write(String(value))
  }

  get length() {
    return this.tokens().length
  }

  item(index: number) {
    return this.tokens()[index >>> 0] ?? null
  }

  contains(token: string) {
    return this.tokens().includes(String(token))
  }

  add(...values: string[]) {
    const tokens = new Set(this.tokens())
    for (const value of values.map(String)) {
      this.validate(value)
      tokens.add(value)
    }
    this.update(tokens)
  }

  remove(...values: string[]) {
    const tokens = new Set(this.tokens())
    for (const value of values.map(String)) {
      this.validate(value)
      tokens.delete(value)
    }
    this.update(tokens)
  }

  toggle(value: string, force?: boolean) {
    const token = String(value)
    this.validate(token)
    const present = this.contains(token)
    const next = force === undefined ? !present : Boolean(force)
    if (next !== present) {
      if (next) this.add(token)
      else this.remove(token)
    }
    return next
  }

  replace(from: string, to: string) {
    const token = String(from)
    const replacement = String(to)
    this.validate(token)
    this.validate(replacement)
    const tokens = this.tokens()
    if (!tokens.includes(token)) return false
    this.update(new Set(tokens.map((value) => (value === token ? replacement : value))))
    return true
  }

  supports(token: string): boolean {
    throw new TypeError('This token list has no supported tokens.')
  }

  entries() {
    return this.tokens().entries()
  }

  keys() {
    return this.tokens().keys()
  }

  values() {
    return this.tokens().values()
  }

  forEach(
    callback: (value: string, index: number, list: DOMTokenList) => void,
    thisArg?: unknown,
  ) {
    for (let index = 0; index < this.length; index++)
      callback.call(thisArg, this.item(index)!, index, this)
  }

  [Symbol.iterator]() {
    return this.values()
  }

  toString() {
    return this.value
  }
}
