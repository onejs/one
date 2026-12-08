import type { Keyboard as AndroidKeyboard } from "../platform/keyboard.android.js"
import type { One as BrowserApp } from "../index.js"
import type { LinuxDesktopSubscriber } from "../desktop/linuxEventTypes.js"

export * from "../index.js"

export declare const onLinuxDesktopEvent: LinuxDesktopSubscriber
type WebApp = typeof BrowserApp

export declare const One: Omit<WebApp, 'platform'> & {
  readonly Keyboard: typeof AndroidKeyboard
  readonly platform: 'web' | 'ios' | 'android' | 'macos' | 'linux' | 'windows'
  readonly openSettings: () => Promise<void>
}
export declare const { platform }: typeof One
export type { ScrollEvent, ScrollHandle } from "../platform/Scroll.js"
export type { IOSScreenHandles, NativeHandleCallback } from "../platform/nativeHandle.ios.js"
export type { VirtualListHandle, VirtualListProps } from "../ui/virtualListTypes.js"
export type { ListItemProps, ListRootProps } from "../ui/listTypes.js"
export type { CodeProps } from "../ui/Code.js"
export type { DiffLayout, DiffProps } from "../ui/Diff.js"
