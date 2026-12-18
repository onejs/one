import type { BlurEffect } from "./uikitStackTypes.js";
export type NativeTabGroupOptions = {
    children: readonly string[];
    allowsReordering?: boolean;
    sidebarAppearance?: 'automatic' | 'inline' | 'rootSection';
};
export type NativeTabPlacement = 'automatic' | 'default' | 'optional' | 'movable' | 'pinned' | 'fixed' | 'sidebarOnly';
export type TabBarBlurEffect = 'systemDefault' | BlurEffect;
export type TabBarSystemItem = 'none' | 'bookmarks' | 'contacts' | 'downloads' | 'favorites' | 'featured' | 'history' | 'more' | 'mostRecent' | 'mostViewed' | 'recents' | 'search' | 'topRated';
