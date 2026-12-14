import { restoreDirectoryAccess } from './directoryAccess'
import type { OneFileSystem } from '../specs/OneFileSystem.nitro'
import type { HybridObject } from 'react-native-nitro-modules'

export type FileSystemHybrid = Omit<OneFileSystem, keyof HybridObject<{}> | 'fileExists'>
type FileSystemDriver = { hybrid: FileSystemHybrid; fileExists(uri: string): boolean }

let loadNative: (() => FileSystemDriver) | undefined
let driver: FileSystemDriver | undefined

export function setFileSystemNative(load: () => FileSystemDriver) {
  loadNative = load
}

function nativeDriver(): FileSystemDriver {
  if (!loadNative) throw new Error('One.FileSystem needs a native FileSystem driver')
  if (!driver) {
    restoreDirectoryAccess()
    driver = loadNative()
  }
  return driver
}

export function fileSystemNative(): FileSystemHybrid {
  return nativeDriver().hybrid
}

export function fileExistsNative(uri: string): boolean {
  return nativeDriver().fileExists(uri)
}
