export interface ImageMeta {
    width: number;
    height: number;
    blurDataURL: string;
}
export interface ImageData extends ImageMeta {
    src: string;
}
