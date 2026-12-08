import type { CommandTable, MenuDeclaration } from '../commands/definitions'
import type { OneRouter } from '../router/routeTypes'

export type WindowSize = readonly [number, number]
export type WindowLevel = 'normal' | 'floating'
export type WindowAppearance = 'light' | 'dark' | 'system'
export type WindowSizeOptions = {
  animate?: boolean
  anchor?: 'topLeft' | 'center'
}
export type WindowMode = 'normal' | 'minimized' | 'maximized' | 'fullscreen'
export type WindowRef = {
  id: string
  kind: string
  params: Readonly<Record<string, string>>
}
export type WindowState = {
  focused: boolean
  visible: boolean
  mode: WindowMode
  size: WindowSize
  position?: WindowSize
  scale: number
  display: string
}
export type WindowDeclaration = {
  route: string
  role?: 'settings'
  title?: string
  size: WindowSize
  minSize?: WindowSize
  resizable?: boolean
  restore?: boolean
  tabbing?: 'automatic' | 'preferred' | 'disallowed'
  titleBar?: 'standard' | 'unified' | 'unifiedCompact' | 'content' | 'none'
  background?: 'opaque' | 'translucent' | 'glass' | 'transparent'
  level?: WindowLevel
  hoverWhenInactive?: boolean
  // edges within this many points of another window or the screen dock to it,
  // and windows docked to main move with it
  snap?: number
  menu?: MenuDeclaration
  hideMenu?: readonly string[]
}
export type DesktopDeclaration = {
  windows: Readonly<Record<string, WindowDeclaration>> & { main: WindowDeclaration }
  lastWindowClosed?: 'platform' | 'stay' | 'quit'
  commands?: CommandTable
  menu?: MenuDeclaration
}
export type OpenWindowOptions = {
  owner?: WindowRef
  presentation?: 'window' | 'sheet' | 'panel' | 'tab'
}

interface DesktopWindowRoutes {}

export type WindowKind = keyof DesktopWindowRoutes extends never
  ? string
  : keyof DesktopWindowRoutes & string
export type WindowParams<K extends WindowKind> = K extends keyof DesktopWindowRoutes
  ? OneRouter.InputRouteParams<DesktopWindowRoutes[K]>
  : Record<string, string>

export function defineDesktop<const T extends DesktopDeclaration>(desktop: T): T {
  return desktop
}
