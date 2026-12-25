type Levels = {
    width: number;
    height: number;
    faces: number;
    levels: Uint8Array<ArrayBuffer>[];
};
export type Transcode = (bytes: Uint8Array<ArrayBuffer>, astc: boolean) => Levels | null | Promise<Levels | null>;
export type BlockImage = Omit<Levels, 'faces'> & {
    depth: number;
    blocks: 'astc-4x4' | 'bc7-rgba';
};
export declare const isKtx2: (bytes: Uint8Array) => boolean;
export declare function decodeKtx2(bytes: Uint8Array<ArrayBuffer>): Promise<BlockImage>;
export {};
