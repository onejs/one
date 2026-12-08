import type { AudioPlayer, AudioPlayerOptions, AudioSample, AudioSource, AudioStatus } from "./types.js";
export declare function useAudioPlayer(source?: AudioSource, options?: AudioPlayerOptions): AudioPlayer;
export declare function useAudioPlayerStatus(player: AudioPlayer): AudioStatus;
export declare function useAudioSampleListener(player: AudioPlayer, listener: (sample: AudioSample) => void): void;
