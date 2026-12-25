// App Store processing rejects a binary that links a privacy framework without
// that framework's Info.plist purpose string (ITMS-90683), after the upload has
// already succeeded, and iOS ends an app that asks for the permission without
// one. the required keys come from the system frameworks the app's Mach-O
// images actually load.
import { execFileSync } from 'node:child_process'
import { existsSync, readdirSync } from 'node:fs'
import { join } from 'node:path'

// Apple's framework to purpose-string table for ITMS-90683. AppTrackingTransparency
// stays out: processing accepts it linked without NSUserTrackingUsageDescription, and
// that key makes App Store Connect demand tracking disclosures before review
const purposeKeysByFramework: Record<string, string[]> = {
  AVFoundation: ['NSCameraUsageDescription', 'NSMicrophoneUsageDescription'],
  AVFAudio: ['NSMicrophoneUsageDescription'],
  Contacts: ['NSContactsUsageDescription'],
  ContactsUI: ['NSContactsUsageDescription'],
  CoreBluetooth: ['NSBluetoothAlwaysUsageDescription'],
  CoreLocation: [
    'NSLocationWhenInUseUsageDescription',
    'NSLocationAlwaysAndWhenInUseUsageDescription',
  ],
  CoreMotion: ['NSMotionUsageDescription'],
  CoreNFC: ['NFCReaderUsageDescription'],
  EventKit: [
    'NSCalendarsUsageDescription',
    'NSCalendarsFullAccessUsageDescription',
    'NSCalendarsWriteOnlyAccessUsageDescription',
    'NSRemindersUsageDescription',
    'NSRemindersFullAccessUsageDescription',
  ],
  EventKitUI: [
    'NSCalendarsUsageDescription',
    'NSCalendarsFullAccessUsageDescription',
    'NSCalendarsWriteOnlyAccessUsageDescription',
  ],
  HealthKit: ['NSHealthShareUsageDescription', 'NSHealthUpdateUsageDescription'],
  HomeKit: ['NSHomeKitUsageDescription'],
  LocalAuthentication: ['NSFaceIDUsageDescription'],
  MediaPlayer: ['NSAppleMusicUsageDescription'],
  MusicKit: ['NSAppleMusicUsageDescription'],
  NearbyInteraction: ['NSNearbyInteractionUsageDescription'],
  Photos: ['NSPhotoLibraryUsageDescription', 'NSPhotoLibraryAddUsageDescription'],
  Speech: ['NSSpeechRecognitionUsageDescription'],
}

const purposeActions: Record<string, string> = {
  NSCameraUsageDescription: 'use the camera',
  NSMicrophoneUsageDescription: 'use the microphone',
  NSContactsUsageDescription: 'access your contacts',
  NSBluetoothAlwaysUsageDescription: 'use Bluetooth',
  NSLocationWhenInUseUsageDescription: 'use your location',
  NSLocationAlwaysAndWhenInUseUsageDescription: 'use your location',
  NSMotionUsageDescription: 'access motion and fitness data',
  NFCReaderUsageDescription: 'read NFC tags',
  NSCalendarsUsageDescription: 'access your calendars',
  NSCalendarsFullAccessUsageDescription: 'access your calendars',
  NSCalendarsWriteOnlyAccessUsageDescription: 'add events to your calendar',
  NSRemindersUsageDescription: 'access your reminders',
  NSRemindersFullAccessUsageDescription: 'access your reminders',
  NSHealthShareUsageDescription: 'read your health data',
  NSHealthUpdateUsageDescription: 'save health data',
  NSHomeKitUsageDescription: 'access your home accessories',
  NSFaceIDUsageDescription: 'use Face ID',
  NSAppleMusicUsageDescription: 'access your media library',
  NSNearbyInteractionUsageDescription: 'find nearby devices',
  NSPhotoLibraryUsageDescription: 'access your photo library',
  NSPhotoLibraryAddUsageDescription: 'save to your photo library',
  NSSpeechRecognitionUsageDescription: 'recognize your speech',
}

// the app executable plus every image in the bundle's Frameworks directory
export function iosBundleImages(bundle: string, executable: string) {
  const images = [executable]
  const frameworks = join(bundle, 'Frameworks')
  if (!existsSync(frameworks)) return images
  for (const entry of readdirSync(frameworks)) {
    if (entry.endsWith('.dylib')) images.push(join(frameworks, entry))
    if (entry.endsWith('.framework'))
      images.push(join(frameworks, entry, entry.slice(0, -'.framework'.length)))
  }
  return images
}

// each purpose key the images' system frameworks require that info lacks,
// with the frameworks that require it
export function missingIOSPurposeStrings(
  info: Record<string, unknown>,
  images: readonly string[],
) {
  const loads = execFileSync('otool', ['-L', ...images], {
    encoding: 'utf8',
    maxBuffer: 16 * 1024 * 1024,
    windowsHide: true,
  })
  const frameworks = new Set(
    [...loads.matchAll(/\/System\/Library\/Frameworks\/(\w+)\.framework\//g)].map(
      (match) => match[1]!,
    ),
  )
  const missing = new Map<string, string[]>()
  for (const framework of [...frameworks].sort()) {
    for (const key of purposeKeysByFramework[framework] ?? []) {
      const value = info[key]
      if (typeof value === 'string' && value.trim()) continue
      missing.set(key, [...(missing.get(key) ?? []), framework])
    }
  }
  return missing
}

// a framework One links for a service the app reaches, whose purpose the app
// did not declare in native.app, gets a plain statement of what it allows
export function defaultIOSPurposeStrings(
  info: Record<string, unknown>,
  images: readonly string[],
  appName: string,
) {
  for (const key of missingIOSPurposeStrings(info, images).keys())
    info[key] =
      `Allow ${appName} to ${purposeActions[key]} when a feature you use needs it.`
}
