export type FileEncoding = 'utf8' | 'base64'

export interface FileDirectories {
  documents: string
  cache: string
  applicationSupport: string
  temporary: string
}

export interface FileInfo {
  uri: string
  exists: boolean
  isDirectory: boolean
  size?: number
  modifiedAt?: number
}

export interface FileEntry {
  name: string
  uri: string
  isDirectory: boolean
}

// native backing for the File, Directory, Paths and FileHandle classes,
// mirroring expo-file-system. sync methods block the calling thread like
// their expo counterparts (textSync, writeSync, list, open); the Async
// twins run on the module queue. the js entry validates arguments first,
// so native trusts shapes but still guards.

export interface DiskSpace {
  available: number
  total: number
}

export interface PathStat {
  exists: boolean
  isDirectory?: boolean
}

export interface ListedEntry {
  name: string
  uri: string
  isDirectory: boolean
}

export interface DetailedFileInfo {
  exists: boolean
  size: number
  modificationTime?: number
  creationTime?: number
  mimeType: string
}

export interface DetailedDirectoryInfo {
  exists: boolean
  size?: number
  modificationTime?: number
  creationTime?: number
  files?: string[]
}
