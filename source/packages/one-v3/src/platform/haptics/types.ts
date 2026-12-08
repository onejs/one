export type HapticImpact = 'light' | 'medium' | 'heavy' | 'soft' | 'rigid'
export type HapticNotification = 'success' | 'warning' | 'error'

export type AndroidHaptic =
  | 'clock-tick'
  | 'confirm'
  | 'context-click'
  | 'drag-start'
  | 'gesture-end'
  | 'gesture-start'
  | 'keyboard-press'
  | 'keyboard-release'
  | 'keyboard-tap'
  | 'long-press'
  | 'no-haptics'
  | 'reject'
  | 'segment-frequent-tick'
  | 'segment-tick'
  | 'text-handle-move'
  | 'toggle-off'
  | 'toggle-on'
  | 'virtual-key'
  | 'virtual-key-release'

export interface Haptics {
  selection(): void
  impact(style: HapticImpact): void
  notification(type: HapticNotification): void
  performAndroidHaptics(type: AndroidHaptic): void
}
