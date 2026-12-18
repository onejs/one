import type { BlurEffect } from './uikitStackTypes'

export type NativeTabGroupOptions = {
  children: readonly string[]
  allowsReordering?: boolean
  sidebarAppearance?: 'automatic' | 'inline' | 'rootSection'
}
export type NativeTabPlacement =
  | 'automatic'
  | 'default'
  | 'optional'
  | 'movable'
  | 'pinned'
  | 'fixed'
  | 'sidebarOnly'
// the tab bar's own default, or a UIKit blur
export type TabBarBlurEffect = 'systemDefault' | BlurEffect

export type TabBarSystemItem =
  | 'none'
  | 'bookmarks'
  | 'contacts'
  | 'downloads'
  | 'favorites'
  | 'featured'
  | 'history'
  | 'more'
  | 'mostRecent'
  | 'mostViewed'
  | 'recents'
  | 'search'
  | 'topRated'
