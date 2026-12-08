export type HydrateMode = 'load' | 'paint' | 'intent';
export declare function earlyLinkTaps(reloadOnMissingAssets: boolean, deferred?: {
    mode: Exclude<HydrateMode, 'load'>;
    preloads: string[];
    entry: string;
}): string;
