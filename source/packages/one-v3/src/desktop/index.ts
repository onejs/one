export { defineDesktop } from './definitions'
export type {
  DesktopDeclaration,
  OpenWindowOptions,
  WindowDeclaration,
  WindowMode,
  WindowRef,
  WindowState,
} from './definitions'
export {
  openWindow,
  quitApp,
  useAppEvent,
  useDesktopCapabilities,
  useWindow,
  useWindows,
} from './runtime'
