import type { Keyboard as AndroidKeyboard } from '../platform/keyboard.android'
import type { One as BrowserApp } from '../index'
import type { LinuxDesktopSubscriber } from '../desktop/linuxEventTypes'

export * from '../index'

export declare const onLinuxDesktopEvent: LinuxDesktopSubscriber
type WebApp = typeof BrowserApp

export declare const One: Omit<WebApp, 'platform'> & {
  readonly Keyboard: typeof AndroidKeyboard
  readonly platform: 'web' | 'ios' | 'android' | 'macos' | 'linux' | 'windows'
  readonly openSettings: () => Promise<void>
}
export declare const { platform }: typeof One
export type { ScrollEvent, ScrollHandle } from '../platform/Scroll'
export type { IOSScreenHandles, NativeHandleCallback } from '../platform/nativeHandle.ios'
export type { VirtualListHandle, VirtualListProps } from '../ui/virtualListTypes'
export type { ListItemProps, ListRootProps } from '../ui/listTypes'
export type { CodeProps } from '../ui/Code'
export type { DiffLayout, DiffProps } from '../ui/Diff'
