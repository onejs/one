import { NSApplication } from 'one/macos/AppKit'

export { ATTrackingManager } from 'one/macos/AppTrackingTransparency'
export { Bundle } from 'one/macos/Foundation'

export const trackingUsage = 'set ios.infoPlist.NSUserTrackingUsageDescription'

export async function appIsActive() {
  return (await NSApplication.shared).isActive
}
