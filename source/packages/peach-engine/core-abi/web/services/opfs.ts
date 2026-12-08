import {
  closeSync,
  existsSync,
  fsyncSync,
  ftruncateSync,
  mkdirSync,
  openSync,
  readdirSync,
  readFileSync,
  readSync,
  rmSync,
  statSync,
  writeFileSync,
  writeSync,
} from 'node:fs'
import { join, resolve } from 'node:path'
import { resolveProfileStorageDir } from './storage'

// cold-path Origin Private File System (navigator.storage.getDirectory) under the active profile.
function opfsRoot(): string {
  const dir = join(resolveProfileStorageDir(), 'opfs')
  mkdirSync(dir, { recursive: true })
  return dir
}

function safeChildPath(parent: string, name: string): string {
  if (
    !name ||
    name === '.' ||
    name === '..' ||
    name.includes('/') ||
    name.includes('\\') ||
    name.includes('\0')
  ) {
    throw new Error(`Invalid OPFS entry name: ${name}`)
  }
  const child = resolve(parent, name)
  if (!child.startsWith(parent + '/') && child !== parent) {
    throw new Error(`OPFS path escapes root: ${name}`)
  }
  return child
}

class DuoSyncAccessHandle {
  private fd: number | null

  constructor(path: string) {
    this.fd = openSync(path, 'r+')
  }

  private ensureFd(): number {
    if (this.fd === null) throw new Error('SyncAccessHandle is closed')
    return this.fd
  }

  getSize(): number {
    const fd = this.ensureFd()
    const stats = statSync(`/dev/fd/${fd}`)
    return stats.size
  }

  truncate(newSize: number): void {
    ftruncateSync(this.ensureFd(), Math.max(0, Math.floor(newSize)))
  }

  read(buffer: ArrayBuffer | ArrayBufferView, options?: { at?: number }): number {
    const view =
      buffer instanceof ArrayBuffer
        ? new Uint8Array(buffer)
        : new Uint8Array(buffer.buffer, buffer.byteOffset, buffer.byteLength)
    return readSync(this.ensureFd(), view, 0, view.byteLength, options?.at ?? null)
  }

  write(buffer: ArrayBuffer | ArrayBufferView, options?: { at?: number }): number {
    const view =
      buffer instanceof ArrayBuffer
        ? new Uint8Array(buffer)
        : new Uint8Array(buffer.buffer, buffer.byteOffset, buffer.byteLength)
    return writeSync(this.ensureFd(), view, 0, view.byteLength, options?.at ?? null)
  }

  flush(): void {
    fsyncSync(this.ensureFd())
  }

  close(): void {
    if (this.fd !== null) {
      closeSync(this.fd)
      this.fd = null
    }
  }
}

class DuoWritableFileStream {
  private readonly path: string
  private chunks: Uint8Array[] = []

  constructor(path: string, keepExistingData: boolean) {
    this.path = path
    if (keepExistingData && existsSync(path)) {
      this.chunks.push(new Uint8Array(readFileSync(path)))
    }
  }

  async write(
    data:
      | string
      | ArrayBuffer
      | ArrayBufferView
      | Blob
      | { type: string; data?: unknown },
  ): Promise<void> {
    if (typeof data === 'string') {
      this.chunks.push(new TextEncoder().encode(data))
      return
    }
    if (data instanceof ArrayBuffer) {
      this.chunks.push(new Uint8Array(data))
      return
    }
    if (ArrayBuffer.isView(data)) {
      this.chunks.push(new Uint8Array(data.buffer, data.byteOffset, data.byteLength))
      return
    }
    if (data instanceof Blob) {
      this.chunks.push(new Uint8Array(await data.arrayBuffer()))
      return
    }
    if (
      data &&
      typeof data === 'object' &&
      'type' in data &&
      data.type === 'write' &&
      'data' in data
    ) {
      const inner = data.data
      if (
        typeof inner === 'string' ||
        inner instanceof ArrayBuffer ||
        ArrayBuffer.isView(inner) ||
        inner instanceof Blob
      ) {
        await this.write(inner)
      }
    }
  }

  async close(): Promise<void> {
    let total = 0
    for (const c of this.chunks) total += c.byteLength
    const merged = new Uint8Array(total)
    let offset = 0
    for (const c of this.chunks) {
      merged.set(c, offset)
      offset += c.byteLength
    }
    writeFileSync(this.path, merged)
    this.chunks = []
  }

  async abort(): Promise<void> {
    this.chunks = []
  }
}

class DuoFileHandle {
  readonly kind = 'file' as const
  readonly name: string
  private readonly path: string

  constructor(name: string, path: string) {
    this.name = name
    this.path = path
  }

  async getFile(): Promise<File> {
    const bytes = readFileSync(this.path)
    const stats = statSync(this.path)
    return new File([bytes], this.name, { lastModified: stats.mtimeMs })
  }

  async createWritable(options?: {
    keepExistingData?: boolean
  }): Promise<DuoWritableFileStream> {
    if (!existsSync(this.path)) writeFileSync(this.path, new Uint8Array())
    return new DuoWritableFileStream(this.path, Boolean(options?.keepExistingData))
  }

  async createSyncAccessHandle(): Promise<DuoSyncAccessHandle> {
    if (!existsSync(this.path)) writeFileSync(this.path, new Uint8Array())
    return new DuoSyncAccessHandle(this.path)
  }

  async isSameEntry(other: unknown): Promise<boolean> {
    return other instanceof DuoFileHandle && other.path === this.path
  }
}

class DuoDirectoryHandle {
  readonly kind = 'directory' as const
  readonly name: string
  private readonly path: string

  constructor(name: string, path: string) {
    this.name = name
    this.path = path
  }

  async getFileHandle(
    name: string,
    options?: { create?: boolean },
  ): Promise<DuoFileHandle> {
    const child = safeChildPath(this.path, name)
    if (!existsSync(child)) {
      if (!options?.create) throw new Error(`OPFS file not found: ${name}`)
      writeFileSync(child, new Uint8Array())
    } else if (statSync(child).isDirectory()) {
      throw new Error(`OPFS entry is a directory: ${name}`)
    }
    return new DuoFileHandle(name, child)
  }

  async getDirectoryHandle(
    name: string,
    options?: { create?: boolean },
  ): Promise<DuoDirectoryHandle> {
    const child = safeChildPath(this.path, name)
    if (!existsSync(child)) {
      if (!options?.create) throw new Error(`OPFS directory not found: ${name}`)
      mkdirSync(child, { recursive: true })
    } else if (!statSync(child).isDirectory()) {
      throw new Error(`OPFS entry is a file: ${name}`)
    }
    return new DuoDirectoryHandle(name, child)
  }

  async removeEntry(name: string, options?: { recursive?: boolean }): Promise<void> {
    const child = safeChildPath(this.path, name)
    if (!existsSync(child)) throw new Error(`OPFS entry not found: ${name}`)
    rmSync(child, { recursive: Boolean(options?.recursive), force: false })
  }

  async *entries(): AsyncGenerator<[string, DuoFileHandle | DuoDirectoryHandle]> {
    if (!existsSync(this.path)) return
    for (const entry of readdirSync(this.path, { withFileTypes: true })) {
      const child = join(this.path, entry.name)
      yield [
        entry.name,
        entry.isDirectory()
          ? new DuoDirectoryHandle(entry.name, child)
          : new DuoFileHandle(entry.name, child),
      ]
    }
  }

  async *keys(): AsyncGenerator<string> {
    for await (const [name] of this.entries()) yield name
  }

  async *values(): AsyncGenerator<DuoFileHandle | DuoDirectoryHandle> {
    for await (const [, handle] of this.entries()) yield handle
  }

  [Symbol.asyncIterator]() {
    return this.entries()
  }

  async isSameEntry(other: unknown): Promise<boolean> {
    return other instanceof DuoDirectoryHandle && other.path === this.path
  }
}

export function installOpfsService(): void {
  let nav: object =
    typeof globalThis.navigator === 'object' && globalThis.navigator !== null
      ? globalThis.navigator
      : {}
  if (!('navigator' in globalThis)) {
    Object.defineProperty(globalThis, 'navigator', {
      value: nav,
      configurable: true,
      writable: true,
    })
  }
  if (!('storage' in nav)) {
    Object.defineProperty(nav, 'storage', {
      value: {
        async getDirectory(): Promise<DuoDirectoryHandle> {
          return new DuoDirectoryHandle('', opfsRoot())
        },
        async estimate(): Promise<{ usage: number; quota: number }> {
          return { usage: 0, quota: 1024 * 1024 * 1024 }
        },
        async persist(): Promise<boolean> {
          return true
        },
        async persisted(): Promise<boolean> {
          return true
        },
      },
      configurable: true,
      writable: true,
    })
  }
}
