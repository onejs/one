export type PhotoLibraryPermissionStatus = 'notDetermined' | 'restricted' | 'denied' | 'authorized' | 'limited';
export type PhotoLibraryMediaType = 'image' | 'video' | 'audio' | 'unknown';
export interface PhotoLibraryAsset {
    identifier: string;
    mediaType: PhotoLibraryMediaType;
    width: number;
    height: number;
    durationMs: number;
    creationDateMs?: number;
    isFavorite: boolean;
    isLivePhoto: boolean;
}
export interface PhotoLibraryAssetPage {
    assets: PhotoLibraryAsset[];
    totalCount: number;
}
export interface PhotoLibraryAlbum {
    identifier: string;
    title: string;
}
export interface PhotoLibraryAlbumPage {
    albums: PhotoLibraryAlbum[];
    totalCount: number;
}
