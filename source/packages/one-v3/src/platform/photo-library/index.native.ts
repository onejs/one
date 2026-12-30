import { PhotoLibraryNotFoundError, PhotoLibraryPermissionError } from '../errors'
import { rethrowNativeError } from '../nativeError'
import {
  createNativeService,
  isAndroid,
  prepareNativeService,
} from '../serviceDriver.native'
import { PhotoLibrary as unavailablePhotoLibrary } from './unavailable'
import type { OnePhotoLibrary } from '../specs/OnePhotoLibrary.nitro'
import type {
  PhotoLibraryAsset,
  PhotoLibraryAssetPage,
  PhotoLibraryAlbum,
  PhotoLibraryAlbumPage,
  PhotoLibraryMediaType,
  PhotoLibraryPermissionStatus,
} from './contracts'

export type {
  PhotoLibraryAsset,
  PhotoLibraryAssetPage,
  PhotoLibraryAlbum,
  PhotoLibraryAlbumPage,
  PhotoLibraryMediaType,
  PhotoLibraryPermissionStatus,
}

let hybrid: OnePhotoLibrary | undefined

function native(): OnePhotoLibrary {
  hybrid ??= createNativeService<OnePhotoLibrary>('OnePhotoLibrary')
  return hybrid
}

function withNative<T>(run: (driver: OnePhotoLibrary) => Promise<T>): Promise<T> {
  if (hybrid) return run(hybrid).catch(rethrowNativeError)
  return prepareNativeService('OnePhotoLibrary')
    .then(() => run(native()))
    .catch(rethrowNativeError)
}

function getAddPermissionStatus(): PhotoLibraryPermissionStatus {
  try {
    return native().getAddPermissionStatus()
  } catch (error) {
    return rethrowNativeError(error)
  }
}

function requestAddPermission(): Promise<PhotoLibraryPermissionStatus> {
  return withNative((driver) => driver.requestAddPermission())
}

function getReadPermissionStatus(): PhotoLibraryPermissionStatus {
  try {
    return native().getReadPermissionStatus()
  } catch (error) {
    return rethrowNativeError(error)
  }
}

function requestReadPermission(): Promise<PhotoLibraryPermissionStatus> {
  return withNative((driver) => driver.requestReadPermission())
}

function presentLimitedLibraryPicker(): Promise<string[]> {
  return withNative((driver) => driver.presentLimitedLibraryPicker())
}

function listAssets(offset = 0, limit = 50): Promise<PhotoLibraryAssetPage> {
  return withNative((driver) => driver.listAssets(offset, limit))
}

function getAsset(identifier: string): Promise<PhotoLibraryAsset> {
  return withNative((driver) => driver.getAsset(identifier))
}

function listAlbums(offset = 0, limit = 50): Promise<PhotoLibraryAlbumPage> {
  return withNative((driver) => driver.listAlbums(offset, limit))
}

function getAlbum(identifier: string): Promise<PhotoLibraryAlbum> {
  return withNative((driver) => driver.getAlbum(identifier))
}

function createAlbum(title: string): Promise<string> {
  return withNative((driver) => driver.createAlbum(title))
}

function renameAlbum(identifier: string, title: string): Promise<void> {
  return withNative((driver) => driver.renameAlbum(identifier, title))
}

function listAlbumAssets(
  identifier: string,
  offset = 0,
  limit = 50,
): Promise<PhotoLibraryAssetPage> {
  return withNative((driver) => driver.listAlbumAssets(identifier, offset, limit))
}

function addAssetToAlbum(
  albumIdentifier: string,
  assetIdentifier: string,
): Promise<void> {
  return withNative((driver) => driver.addAssetToAlbum(albumIdentifier, assetIdentifier))
}

function removeAssetFromAlbum(
  albumIdentifier: string,
  assetIdentifier: string,
): Promise<void> {
  return withNative((driver) =>
    driver.removeAssetFromAlbum(albumIdentifier, assetIdentifier),
  )
}

function deleteAlbum(identifier: string): Promise<void> {
  return withNative((driver) => driver.deleteAlbum(identifier))
}

function setFavorite(identifier: string, favorite: boolean): Promise<void> {
  return withNative((driver) => driver.setFavorite(identifier, favorite))
}

function deleteAsset(identifier: string): Promise<void> {
  return withNative((driver) => driver.deleteAsset(identifier))
}

function replaceImageContent(identifier: string, uri: string): Promise<void> {
  return withNative((driver) => driver.replaceImageContent(identifier, uri))
}

function replaceVideoContent(identifier: string, uri: string): Promise<void> {
  return withNative((driver) => driver.replaceVideoContent(identifier, uri))
}

function revertAssetContent(identifier: string): Promise<void> {
  return withNative((driver) => driver.revertAssetContent(identifier))
}

function exportOriginalAsset(identifier: string, allowNetwork = false): Promise<string> {
  return withNative((driver) => driver.exportOriginalAsset(identifier, allowNetwork))
}

function exportCurrentImage(identifier: string, allowNetwork = false): Promise<string> {
  return withNative((driver) => driver.exportCurrentImage(identifier, allowNetwork))
}

function exportCurrentVideo(identifier: string, allowNetwork = false): Promise<string> {
  return withNative((driver) => driver.exportCurrentVideo(identifier, allowNetwork))
}

function saveImage(uri: string): Promise<string> {
  return withNative((driver) => driver.saveImage(uri))
}

function saveVideo(uri: string): Promise<string> {
  return withNative((driver) => driver.saveVideo(uri))
}

const nativePhotoLibrary = Object.freeze({
  PermissionError: PhotoLibraryPermissionError,
  NotFoundError: PhotoLibraryNotFoundError,
  getAddPermissionStatus,
  requestAddPermission,
  getReadPermissionStatus,
  requestReadPermission,
  presentLimitedLibraryPicker,
  listAssets,
  getAsset,
  listAlbums,
  getAlbum,
  createAlbum,
  renameAlbum,
  listAlbumAssets,
  addAssetToAlbum,
  removeAssetFromAlbum,
  deleteAlbum,
  setFavorite,
  deleteAsset,
  replaceImageContent,
  replaceVideoContent,
  revertAssetContent,
  exportOriginalAsset,
  exportCurrentImage,
  exportCurrentVideo,
  saveImage,
  saveVideo,
})

// Android implements 17 of 25 methods over MediaStore. Collection
// membership and content edits have no Android equivalent, so those 8
// keep the exact unavailable contract.
const androidPhotoLibrary = Object.freeze({
  ...nativePhotoLibrary,
  createAlbum: unavailablePhotoLibrary.createAlbum,
  renameAlbum: unavailablePhotoLibrary.renameAlbum,
  addAssetToAlbum: unavailablePhotoLibrary.addAssetToAlbum,
  removeAssetFromAlbum: unavailablePhotoLibrary.removeAssetFromAlbum,
  deleteAlbum: unavailablePhotoLibrary.deleteAlbum,
  replaceImageContent: unavailablePhotoLibrary.replaceImageContent,
  replaceVideoContent: unavailablePhotoLibrary.replaceVideoContent,
  revertAssetContent: unavailablePhotoLibrary.revertAssetContent,
})

export const PhotoLibrary: typeof nativePhotoLibrary = isAndroid()
  ? androidPhotoLibrary
  : nativePhotoLibrary
