import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { PhotoLibraryNotFoundError, PhotoLibraryPermissionError } from '../errors'
import type {
  PhotoLibraryAlbum,
  PhotoLibraryAlbumPage,
  PhotoLibraryAsset,
  PhotoLibraryAssetPage,
  PhotoLibraryPermissionStatus,
} from './contracts'

export type * from './contracts'

const call = <Result>(method: string, options?: object) =>
  callAndroidService<Result>('PhotoLibrary', method, options)

export const PhotoLibrary = Object.freeze({
  PermissionError: PhotoLibraryPermissionError,
  NotFoundError: PhotoLibraryNotFoundError,
  getAddPermissionStatus: () =>
    callAndroidServiceSync<PhotoLibraryPermissionStatus>(
      'PhotoLibrary',
      'getAddPermissionStatus',
    ),
  requestAddPermission: () => call<PhotoLibraryPermissionStatus>('requestAddPermission'),
  getReadPermissionStatus: () =>
    callAndroidServiceSync<PhotoLibraryPermissionStatus>(
      'PhotoLibrary',
      'getReadPermissionStatus',
    ),
  requestReadPermission: () =>
    call<PhotoLibraryPermissionStatus>('requestReadPermission'),
  presentLimitedLibraryPicker: () => call<string[]>('presentLimitedLibraryPicker'),
  listAssets: (offset = 0, limit = 50) =>
    call<PhotoLibraryAssetPage>('listAssets', { offset, limit }),
  getAsset: (identifier: string) => call<PhotoLibraryAsset>('getAsset', { identifier }),
  listAlbums: (offset = 0, limit = 50) =>
    call<PhotoLibraryAlbumPage>('listAlbums', { offset, limit }),
  getAlbum: (identifier: string) => call<PhotoLibraryAlbum>('getAlbum', { identifier }),
  createAlbum: (title: string) => call<string>('createAlbum', { title }),
  renameAlbum: (identifier: string, title: string) =>
    call<void>('renameAlbum', { identifier, title }),
  listAlbumAssets: (identifier: string, offset = 0, limit = 50) =>
    call<PhotoLibraryAssetPage>('listAlbumAssets', { identifier, offset, limit }),
  addAssetToAlbum: (albumIdentifier: string, assetIdentifier: string) =>
    call<void>('addAssetToAlbum', { albumIdentifier, assetIdentifier }),
  removeAssetFromAlbum: (albumIdentifier: string, assetIdentifier: string) =>
    call<void>('removeAssetFromAlbum', { albumIdentifier, assetIdentifier }),
  deleteAlbum: (identifier: string) => call<void>('deleteAlbum', { identifier }),
  setFavorite: (identifier: string, favorite: boolean) =>
    call<void>('setFavorite', { identifier, favorite }),
  deleteAsset: (identifier: string) => call<void>('deleteAsset', { identifier }),
  replaceImageContent: (identifier: string, uri: string) =>
    call<void>('replaceImageContent', { identifier, uri }),
  replaceVideoContent: (identifier: string, uri: string) =>
    call<void>('replaceVideoContent', { identifier, uri }),
  revertAssetContent: (identifier: string) =>
    call<void>('revertAssetContent', { identifier }),
  exportOriginalAsset: (identifier: string, allowNetwork = false) =>
    call<string>('exportOriginalAsset', { identifier, allowNetwork }),
  exportCurrentImage: (identifier: string, allowNetwork = false) =>
    call<string>('exportCurrentImage', { identifier, allowNetwork }),
  exportCurrentVideo: (identifier: string, allowNetwork = false) =>
    call<string>('exportCurrentVideo', { identifier, allowNetwork }),
  saveImage: (uri: string) => call<string>('saveImage', { uri }),
  saveVideo: (uri: string) => call<string>('saveVideo', { uri }),
})
