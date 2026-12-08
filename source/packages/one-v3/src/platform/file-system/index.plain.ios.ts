import { createNativeHybrid } from '../nativeHybrid'
import { setFileSystemNative } from './nativeDriver'
import type { OneFileSystem } from '../specs/OneFileSystem.nitro'

function isFileSystemDriver(value: unknown): value is OneFileSystem {
  return (
    value != null &&
    typeof value === 'object' &&
    'name' in value &&
    value.name === 'OneFileSystem'
  )
}

setFileSystemNative(() => {
  const hybrid = createNativeHybrid('OneFileSystem', isFileSystemDriver)
  return { hybrid, fileExists: (uri) => hybrid.fileExists(uri) }
})

export * from './nativeFileSystem'
