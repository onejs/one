import type { StorageHost } from '../../web/coreContract'

export class Storage {
  readonly #host: StorageHost

  constructor(host: StorageHost) {
    this.#host = host
  }

  get length() {
    return this.#host.length()
  }

  key(index: number) {
    return this.#host.key(index >>> 0)
  }

  getItem(key: string) {
    return this.#host.get(String(key))
  }

  setItem(key: string, value: string) {
    this.#host.set(String(key), String(value))
  }

  removeItem(key: string) {
    this.#host.remove(String(key))
  }

  clear() {
    this.#host.clear()
  }
}

export function installDOMStorage(host: StorageHost) {
  const storage = new Storage(host)
  const localStorage = new Proxy(storage, {
    get(target, key) {
      return typeof key !== 'string' || key in target
        ? Reflect.get(target, key, target)
        : (target.getItem(key) ?? undefined)
    },
    set(target, key, value) {
      if (typeof key !== 'string') return false
      target.setItem(key, value)
      return true
    },
    deleteProperty(target, key) {
      if (typeof key !== 'string') return false
      target.removeItem(key)
      return true
    },
    has(target, key) {
      return key in target || (typeof key === 'string' && target.getItem(key) !== null)
    },
    ownKeys(target) {
      return Array.from({ length: target.length }, (_, index) =>
        target.key(index),
      ).filter((key): key is string => key !== null && !(key in target))
    },
    getOwnPropertyDescriptor(target, key) {
      if (typeof key !== 'string' || key in target) return undefined
      const value = target.getItem(key)
      return value === null
        ? undefined
        : { value, enumerable: true, configurable: true, writable: true }
    },
  })
  // native methods keep their original receiver when the named getters are present
  for (const name of ['key', 'getItem', 'setItem', 'removeItem', 'clear'] as const)
    Object.defineProperty(storage, name, {
      configurable: true,
      value: storage[name].bind(storage),
    })
  Object.defineProperties(globalThis, {
    localStorage: { value: localStorage, configurable: true },
    Storage: { value: Storage, configurable: true, writable: true },
  })
}
