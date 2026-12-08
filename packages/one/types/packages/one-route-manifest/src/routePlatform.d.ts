export type RenderMode = 'spa' | 'ssg' | 'ssr';
export type RoutePlatform = 'web' | 'ios' | 'android' | 'macos' | 'linux' | 'windows' | 'native';
export declare function platformSuffixes(platform: string): string[];
