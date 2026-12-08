import { callAndroidService } from '../androidService'
import { setFileSystemNative, type FileSystemHybrid } from './nativeDriver'
import type { FileEncoding, FileEntry } from './contracts'

type Reply<T> = { value: T } | { error: string }

declare global {
  function __peachCall<T>(op: 'androidFileSystem', method: string, args: string): Reply<T>
}

function unwrap<T>(reply: Reply<T>): T {
  if ('error' in reply) throw new Error(reply.error)
  return reply.value
}

function sync<Result>(method: string, args: object = {}): Result {
  return unwrap(__peachCall<Result>('androidFileSystem', method, JSON.stringify(args)))
}

async function call<Result>(method: string, args?: object): Promise<Result> {
  return unwrap(await callAndroidService<Reply<Result>>('FileSystem', method, args))
}

function fromBase64(data: string): ArrayBuffer {
  return Uint8Array.from(atob(data), (value) => value.charCodeAt(0)).buffer
}

function toBase64(data: ArrayBuffer): string {
  const bytes = new Uint8Array(data)
  const blocks: string[] = []
  for (let offset = 0; offset < bytes.length; offset += 16384) {
    blocks.push(String.fromCharCode(...bytes.subarray(offset, offset + 16384)))
  }
  return btoa(blocks.join(''))
}

function encoded(uri: string, data: string, encoding: FileEncoding, append = false) {
  return { uri, data, base64: encoding === 'base64', append }
}

const hybrid: FileSystemHybrid = {
  getDirectories: () => sync('getDirectories'),
  getDiskSpace: () => sync('getDiskSpace'),
  getBundleDirectory: () => 'asset:///',
  getInfo: (uri) => call('getInfo', { uri }),
  readDirectory: (uri) => call<FileEntry[]>('listEntries', { uri }),
  makeDirectory: (uri, intermediates) => call('makeDirectory', { uri, intermediates }),
  writeFile: (uri, data, encoding) => call('writeData', encoded(uri, data, encoding)),
  copy: (uri, destination) => call('copy', { uri, destination }),
  move: (uri, destination) => call('move', { uri, destination }),
  remove: (uri) => call('delete', { uri }),
  pathInfo: (uri) => sync('pathInfo', { uri }),
  readText: (uri) => sync('readText', { uri }),
  readTextAsync: (uri) => call('readText', { uri }),
  readData: (uri) => fromBase64(sync('readData', { uri })),
  readDataAsync: (uri) => call<string>('readData', { uri }).then(fromBase64),
  readBase64: (uri) => sync('readData', { uri }),
  readBase64Async: (uri) => call('readData', { uri }),
  writeText: (uri, data, encoding, append) =>
    sync('writeData', encoded(uri, data, encoding, append)),
  writeTextAsync: (uri, data, encoding, append) =>
    call('writeData', encoded(uri, data, encoding, append)),
  writeData: (uri, bytes, append) =>
    sync('writeData', encoded(uri, toBase64(bytes), 'base64', append)),
  writeDataAsync: (uri, bytes, append) =>
    call('writeData', encoded(uri, toBase64(bytes), 'base64', append)),
  fileDigest: (uri, algorithm) => call('fileDigest', { uri, algorithm }),
  createFileEntry: (uri, intermediates, overwrite) =>
    sync('createFile', { uri, intermediates, overwrite }),
  createDirectoryEntry: (uri, intermediates, overwrite, idempotent) =>
    sync('createDirectory', { uri, intermediates, overwrite, idempotent }),
  createFileInDirectory: (uri, name) => sync('createChildFile', { uri, name }),
  createSubdirectory: (uri, name) => sync('createChildDirectory', { uri, name }),
  deleteEntry: (uri) => sync('delete', { uri }),
  renameEntry: (uri, name) => sync('rename', { uri, name }),
  copyEntry: (uri, destination, overwrite) =>
    sync('copy', { uri, destination, overwrite }),
  copyEntryAsync: (uri, destination, overwrite) =>
    call('copy', { uri, destination, overwrite }),
  moveEntry: (uri, destination, overwrite) =>
    sync('move', { uri, destination, overwrite }),
  moveEntryAsync: (uri, destination, overwrite) =>
    call('move', { uri, destination, overwrite }),
  listEntries: (uri) => sync('listEntries', { uri }),
  fileDetails: (uri) => sync('fileDetails', { uri }),
  directoryDetails: (uri) => sync('directoryDetails', { uri }),
  openFile: (uri, mode) => sync('openFile', { uri, mode }),
  closeFile: (id) => sync('closeFile', { id }),
  readHandle: (id, length) => fromBase64(sync('readHandle', { id, length })),
  readHandleAsync: (id, length) =>
    call<string>('readHandle', { id, length }).then(fromBase64),
  writeHandle: (id, bytes) => sync('writeHandle', { id, data: toBase64(bytes) }),
  writeHandleAsync: (id, bytes) => call('writeHandle', { id, data: toBase64(bytes) }),
  getHandleOffset: (id) => sync('getHandleOffset', { id }),
  setHandleOffset: (id, offset) => sync('setHandleOffset', { id, offset }),
  getHandleSize: (id) => sync('getHandleSize', { id }),
}

setFileSystemNative(() => ({
  hybrid,
  fileExists(uri) {
    const info = hybrid.pathInfo(uri)
    return info.exists && info.isDirectory === false
  },
}))

export * from './nativeFileSystem'
