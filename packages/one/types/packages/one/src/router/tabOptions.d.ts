import { type ComponentType, type ReactNode } from 'react';
import type { ColorValue } from "../style/nativeStyleTypes.js";
import type { BarImageSource } from "./uikitStackTypes.js";
type ResolvedTabIcon = {
    type: 'image';
    source: BarImageSource;
    imageMode: 'original' | 'template';
    name?: never;
    mode?: never;
} | {
    type: 'sfSymbol' | 'xcasset';
    name: string;
    mode: 'default' | 'monochrome' | 'original';
    source?: never;
    imageMode?: never;
};
export type TabIconProps = {
    color: ColorValue;
    size: number;
    focused: boolean;
};
export type TabIconDescriptor = {
    type: 'image';
    source: BarImageSource | BarImageSource[];
    tinted?: boolean;
} | {
    type: 'sfSymbol' | 'xcasset';
    name: string;
    renderingMode?: 'monochrome' | 'multicolor' | 'hierarchical' | 'palette';
};
export type TabBarIcon = TabIconDescriptor | ComponentType<TabIconProps> | ((props: TabIconProps) => ReactNode | TabIconDescriptor);
export declare function tabIconValue(value: unknown, props: TabIconProps): unknown;
export declare function resolveTabIcon(icon: unknown): ResolvedTabIcon | undefined;
export declare function tabBadge(value: unknown): string | number | undefined;
export {};
