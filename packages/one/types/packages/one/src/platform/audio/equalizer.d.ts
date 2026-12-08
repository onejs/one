import type { AudioEqualizer } from "./types.js";
export declare const audioEqualizerFrequencies: readonly number[];
export declare function readEqualizer(settings: AudioEqualizer): {
    enabled: boolean;
    preamp: number;
    gains: number[];
};
