const ios = [
  {
    sdk: 'iphonesimulator',
    triple: 'arm64-apple-ios17.0-simulator',
    extractionTriple: 'arm64-apple-ios18.0-simulator',
  },
  {
    sdk: 'iphoneos',
    triple: 'arm64-apple-ios17.0',
    extractionTriple: 'arm64-apple-ios18.0',
  },
] as const

const macos = [
  {
    sdk: 'macosx',
    triple: 'arm64-apple-macos26.0',
    extractionTriple: 'arm64-apple-macos26.0',
  },
] as const

export const appleSdkTargets = {
  ios: { domain: 'iOS', minimum: '17.0', sdks: ios },
  macos: { domain: 'macOS', minimum: '26.0', sdks: macos },
} as const

export type AppleSdkPlatform = keyof typeof appleSdkTargets
export type AppleSdk = (typeof appleSdkTargets)[AppleSdkPlatform]['sdks'][number]

// the compilation condition an app build sets for each framework it asks for
export const frameworkFlag = (module: string) => `ONE_SDK_${module.replaceAll('.', '_')}`
