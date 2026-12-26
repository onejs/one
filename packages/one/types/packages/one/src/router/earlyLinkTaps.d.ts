export type HydrateMode = 'load' | 'paint' | 'intent';
type DeferredBoot = {
    mode: Exclude<HydrateMode, 'load'>;
    preloads: string[];
    entry: string;
};
export declare function earlyLinkTaps(reloadOnMissingAssets: boolean, hydration?: 'load' | DeferredBoot): string;
export {};
