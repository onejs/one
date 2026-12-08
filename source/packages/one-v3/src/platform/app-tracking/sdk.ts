import { UIApplication } from 'one/ios/UIKit/UIApplication'

export { ATTrackingManager } from 'one/ios/AppTrackingTransparency/ATTrackingManager'
export { Bundle } from 'one/ios/Foundation/Bundle'

export const trackingUsage = 'set ios.infoPlist.NSUserTrackingUsageDescription'

export async function appIsActive() {
  return (await (await UIApplication.shared).applicationState) === 'active'
}
