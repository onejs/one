import { NitroModules } from 'react-native-nitro-modules'
import { setFileSystemNative } from './nativeDriver'
import type { OneFileSystem } from '../specs/OneFileSystem.nitro'

setFileSystemNative(() => {
  const hybrid = NitroModules.createHybridObject<OneFileSystem>('OneFileSystem')
  return { hybrid, fileExists: (uri) => hybrid.fileExists(uri) }
})

export * from './nativeFileSystem'
