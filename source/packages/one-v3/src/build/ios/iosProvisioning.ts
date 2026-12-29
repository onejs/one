// App Store provisioning through the App Store Connect API. automatic export
// signing reaches for a cloud-managed distribution certificate, which only an
// Admin key may use, so release signing registers each bundle ID, enables the
// capabilities its entitlements imply and signs manually with a profile tied to
// the team's own distribution certificates.
import { execFileSync, spawnSync } from 'node:child_process'
import { createHash, sign } from 'node:crypto'
import {
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import type { appStoreConnectKey } from './appStoreConnect'

type Key = ReturnType<typeof appStoreConnectKey>
export type AppStoreConnectKey = Key
type Entitlements = Record<string, unknown>

const appGroups = 'com.apple.security.application-groups'

// the API can enable these; the rest need the developer portal
const capabilities: Record<string, { type: string; settings?: unknown[] }> = {
  'aps-environment': { type: 'PUSH_NOTIFICATIONS' },
  'com.apple.developer.associated-domains': { type: 'ASSOCIATED_DOMAINS' },
  'com.apple.developer.applesignin': {
    type: 'APPLE_ID_AUTH',
    settings: [
      { key: 'APPLE_ID_AUTH_APP_CONSENT', options: [{ key: 'PRIMARY_APP_CONSENT' }] },
    ],
  },
  [appGroups]: { type: 'APP_GROUPS' },
}

// entitlements every profile carries, which no capability grants
const signingEntitlements = new Set([
  'application-identifier',
  'beta-reports-active',
  'com.apple.application-identifier',
  'com.apple.developer.team-identifier',
  'get-task-allow',
  'keychain-access-groups',
])

type Profile = {
  id: string
  attributes: { name: string; uuid: string; profileContent?: string }
}

function certificateFingerprint(content: string) {
  return createHash('sha1')
    .update(Buffer.from(content, 'base64'))
    .digest('hex')
    .toUpperCase()
}

export function profileCertificateFingerprints(read: (key: string) => string) {
  return Array.from({ length: Number(read('DeveloperCertificates')) }, (_, index) =>
    certificateFingerprint(read(`DeveloperCertificates.${index}`)),
  )
}

export function localSigningIdentities(distributionOnly = false) {
  const listing = execFileSync('security', ['find-identity', '-v', '-p', 'codesigning'], {
    encoding: 'utf8',
    windowsHide: true,
  })
  return new Set(
    Array.from(listing.matchAll(/^\s*\d+\) ([A-F0-9]{40})\s+"([^"\n]+)"/gm))
      .filter(
        ([, , name]) => !distributionOnly || name?.startsWith('Apple Distribution:'),
      )
      .map(([, hash]) => hash!),
  )
}

function token(key: Key) {
  const encode = (value: object) =>
    Buffer.from(JSON.stringify(value)).toString('base64url')
  const now = Math.floor(Date.now() / 1000)
  const body = `${encode({ alg: 'ES256', kid: key.id, typ: 'JWT' })}.${encode({
    iss: key.issuer,
    // backdate iat slightly so a few seconds of runner clock lead never trips ASC 401
    iat: now - 30,
    exp: now + 15 * 60,
    aud: 'appstoreconnect-v1',
  })}`
  const signature = sign('sha256', Buffer.from(body), {
    key: readFileSync(key.file, 'utf8'),
    dsaEncoding: 'ieee-p1363',
  })
  return `${body}.${signature.toString('base64url')}`
}

function client(key: Key) {
  let auth = token(key)
  return async <T>(method: string, path: string, body?: object): Promise<T> => {
    for (let attempt = 0; attempt < 3; attempt++) {
      const response = await fetch(`https://api.appstoreconnect.apple.com/v1${path}`, {
        method,
        headers: {
          authorization: `Bearer ${auth}`,
          ...(body && { 'content-type': 'application/json' }),
        },
        body: body && JSON.stringify({ data: body }),
      })
      if (response.ok) {
        // a DELETE answers 204 with no body
        return JSON.parse((await response.text()) || '{}').data
      }
      const retryable =
        response.status === 401 ||
        response.status === 408 ||
        response.status === 429 ||
        response.status >= 500
      if (retryable && attempt < 2) {
        if (response.status === 401) auth = token(key)
        await new Promise((resolve) => setTimeout(resolve, (attempt + 1) * 1000))
        continue
      }
      throw new Error(
        `App Store Connect ${method} ${path.split('?')[0]} returned ${response.status}: ${(await response.text()).slice(0, 400)}`,
      )
    }
    throw new Error(`App Store Connect ${method} ${path.split('?')[0]} exhausted retries`)
  }
}

function readEntitlements(bundle: string): Entitlements {
  const xml = execFileSync('codesign', ['-d', '--entitlements', '-', '--xml', bundle], {
    encoding: 'utf8',
    stdio: ['ignore', 'pipe', 'ignore'],
    windowsHide: true,
  })
  if (!xml.trim()) return {}
  return JSON.parse(
    execFileSync('plutil', ['-convert', 'json', '-o', '-', '-'], {
      input: xml,
      encoding: 'utf8',
      windowsHide: true,
    }),
  )
}

function readProfile(profile: Profile, identities?: ReadonlySet<string>) {
  const content = profile.attributes.profileContent
  if (!content) throw new Error(`profile ${profile.attributes.name} has no contents`)
  const { extract, devices, entitlements } = decodeProfile(Buffer.from(content, 'base64'))
  return {
    entitlements,
    devices,
    // manual export signing refuses a profile Xcode manages
    xcodeManaged: extract('IsXcodeManaged') === 'true',
    identity:
      identities &&
      profileCertificateFingerprints(extract).find((hash) => identities.has(hash)),
  }
}

export function decodeProfile(input: Buffer) {
  const decoded = execFileSync('security', ['cms', '-D'], {
    input,
    stdio: 'pipe',
    windowsHide: true,
  })
  const extract = (key: string, format = 'raw') =>
    execFileSync('plutil', ['-extract', key, format, '-o', '-', '-'], {
      input: decoded,
      encoding: 'utf8',
      stdio: 'pipe',
      windowsHide: true,
    }).trim()
  const entitlements: Entitlements = JSON.parse(extract('Entitlements', 'json'))
  const devices = spawnSync(
    'plutil',
    ['-extract', 'ProvisionedDevices', 'json', '-o', '-', '-'],
    {
      input: decoded,
      encoding: 'utf8',
      windowsHide: true,
    },
  )
  return {
    entitlements,
    devices: new Set<string>(devices.status === 0 ? JSON.parse(devices.stdout) : []),
    extract,
  }
}

function missingGrants(granted: Entitlements, requested: Entitlements) {
  // a Mac app grants its own sandbox entitlements; app groups are checked below
  const missing = Object.keys(requested).filter(
    (name) =>
      !signingEntitlements.has(name) &&
      !(name.startsWith('com.apple.security.') && name !== appGroups) &&
      !Object.hasOwn(granted, name),
  )
  const groups = granted[appGroups]
  for (const group of [requested[appGroups] ?? []].flat())
    if (!Array.isArray(groups) || !groups.includes(group))
      missing.push(`App Group ${group}`)
  return missing
}

export const profileDirectory = join(
  homedir(),
  'Library',
  'MobileDevice',
  'Provisioning Profiles',
)

const platforms = {
  ios: { register: 'IOS', profileType: 'IOS_APP_STORE', extension: 'mobileprovision' },
  // distribution signing that installs only on the team's registered iPhones
  'ios-adhoc': {
    register: 'IOS',
    profileType: 'IOS_APP_ADHOC',
    extension: 'mobileprovision',
  },
  macos: {
    register: 'MAC_OS',
    profileType: 'MAC_APP_STORE',
    extension: 'provisionprofile',
  },
} as const

async function ensureProfile(
  api: ReturnType<typeof client>,
  bundleId: string,
  name: string,
  requested: Entitlements,
  platform: keyof typeof platforms = 'ios',
  identities?: ReadonlySet<string>,
) {
  const { register, profileType: storeProfile, extension } = platforms[platform]
  const [registered] = await api<
    Array<{ id: string; attributes: { identifier: string } }>
  >(
    'GET',
    `/bundleIds?filter[identifier]=${encodeURIComponent(bundleId)}&limit=200`,
  ).then((ids) => ids.filter((id) => id.attributes.identifier === bundleId))
  const resource =
    registered ??
    (await api<{ id: string }>('POST', '/bundleIds', {
      type: 'bundleIds',
      attributes: { identifier: bundleId, name, platform: register },
    }))

  const enabled = new Set(
    (
      await api<Array<{ attributes: { capabilityType: string } }>>(
        'GET',
        `/bundleIds/${resource.id}/bundleIdCapabilities`,
      )
    ).map((capability) => capability.attributes.capabilityType),
  )
  for (const entitlement of Object.keys(requested)) {
    const capability = capabilities[entitlement]
    if (!capability || enabled.has(capability.type)) continue
    await api('POST', '/bundleIdCapabilities', {
      type: 'bundleIdCapabilities',
      attributes: { capabilityType: capability.type, settings: capability.settings },
      relationships: { bundleId: { data: { type: 'bundleIds', id: resource.id } } },
    })
  }

  // an ad hoc profile lists every enabled iPhone, so one registered later makes it stale
  const devices =
    platform === 'ios-adhoc'
      ? await api<Array<{ id: string; attributes: { udid: string } }>>(
          'GET',
          '/devices?filter[platform]=IOS&filter[status]=ENABLED&limit=200',
        )
      : []

  // the listing carries each profile's content; Xcode-managed profiles appear
  // here but answer 404 by id and cannot sign a manual export, so they are skipped.
  // a profile made before a capability was enabled stays listed but lacks it.
  const listed = await api<
    Array<Profile & { attributes: { profileType: string; profileState: string } }>
  >('GET', `/bundleIds/${resource.id}/profiles?limit=200`)
  let selected: { profile: Profile; identity?: string } | undefined
  const stale: Profile[] = []
  for (const candidate of listed) {
    const { profileType, profileState } = candidate.attributes
    if (profileType !== storeProfile || profileState !== 'ACTIVE') continue
    const {
      entitlements,
      xcodeManaged,
      devices: provisioned,
      identity,
    } = readProfile(candidate, identities)
    if (xcodeManaged || (identities && !identity)) continue
    if (
      missingGrants(entitlements, requested).length ||
      devices.some((device) => !provisioned.has(device.attributes.udid))
    )
      stale.push(candidate)
    else selected ??= { profile: candidate, identity }
  }
  if (!selected) {
    const certificates = (
      await api<
        Array<{
          id: string
          attributes: { expirationDate: string; certificateContent: string }
        }>
      >('GET', '/certificates?filter[certificateType]=DISTRIBUTION&limit=200')
    ).filter(
      ({ attributes }) =>
        Date.parse(attributes.expirationDate) > Date.now() &&
        (!identities ||
          (attributes.certificateContent &&
            identities.has(certificateFingerprint(attributes.certificateContent)))),
    )
    if (!certificates.length)
      throw new Error(
        identities
          ? 'the team has no Apple Distribution certificate matching a valid local signing identity'
          : 'the team has no valid Apple Distribution certificate',
      )
    const created = await api<{ id: string }>('POST', '/profiles', {
      type: 'profiles',
      attributes: {
        name: `${bundleId} ${{ ios: 'App Store', macos: 'Mac App Store', 'ios-adhoc': 'Ad Hoc' }[platform]} ${new Date().toISOString().slice(0, 19)}`,
        profileType: storeProfile,
      },
      relationships: {
        bundleId: { data: { type: 'bundleIds', id: resource.id } },
        certificates: {
          data: (identities ? certificates.slice(0, 1) : certificates).map(({ id }) => ({
            type: 'certificates',
            id,
          })),
        },
        ...(devices.length && {
          devices: { data: devices.map(({ id }) => ({ type: 'devices', id })) },
        }),
      },
    })
    const profile = await api<Profile>('GET', `/profiles/${created.id}`)
    const { entitlements, identity } = readProfile(profile, identities)
    if (identities && !identity)
      throw new Error(
        `the new profile for ${bundleId} lacks its requested signing identity`,
      )
    const missing = missingGrants(entitlements, requested)
    if (missing.length)
      throw new Error(
        `the ${storeProfile} profile for ${bundleId} does not grant ${missing.join(', ')}; enable them for the identifier at https://developer.apple.com/account/resources/identifiers/list`,
      )
    selected = { profile, identity }
  }
  const { profile, identity } = selected
  mkdirSync(profileDirectory, { recursive: true })
  const path = join(profileDirectory, `${profile.attributes.uuid}.${extension}`)
  writeFileSync(path, Buffer.from(profile.attributes.profileContent!, 'base64'))
  // only once a usable profile is installed
  for (const old of stale) {
    await api('DELETE', `/profiles/${old.id}`)
    rmSync(join(profileDirectory, `${old.attributes.uuid}.${extension}`), {
      force: true,
    })
  }
  return { name: profile.attributes.name, path, identity }
}

// an App Store (or, for installs on the team's own iPhones, ad hoc) profile for
// the app and each of its extensions, keyed by bundle ID, granting the
// entitlements each bundle was signed with
export async function ensureIOSAppStoreProfiles(
  app: string,
  key: Key,
  distribution: 'app-store' | 'ad-hoc' = 'app-store',
  signingIdentity?: string,
) {
  const api = client(key)
  let identities = distribution === 'app-store' ? localSigningIdentities(true) : undefined
  if (identities && signingIdentity) {
    if (!identities.has(signingIdentity))
      throw new Error(
        'the selected Apple Distribution identity is not valid in the local Keychain',
      )
    identities = new Set([signingIdentity])
  }
  if (identities?.size === 0)
    throw new Error('no valid Apple Distribution signing identity in the local Keychain')
  const plugins = join(app, 'PlugIns')
  const bundles = [
    app,
    ...(existsSync(plugins)
      ? readdirSync(plugins)
          .filter((entry) => entry.endsWith('.appex'))
          .map((entry) => join(plugins, entry))
      : []),
  ]
  const profiles: Record<string, Awaited<ReturnType<typeof ensureProfile>>> = {}
  for (const bundle of bundles) {
    const info = join(bundle, 'Info.plist')
    const read = (field: string) =>
      execFileSync('plutil', ['-extract', field, 'raw', '-o', '-', info], {
        encoding: 'utf8',
        windowsHide: true,
      }).trim()
    const bundleId = read('CFBundleIdentifier')
    const profile = await ensureProfile(
      api,
      bundleId,
      read('CFBundleName').replace(/[^A-Za-z0-9 ]/g, ' '),
      readEntitlements(bundle),
      distribution === 'ad-hoc' ? 'ios-adhoc' : 'ios',
      identities,
    )
    profiles[bundleId] = profile
    if (profile.identity) identities = new Set([profile.identity])
  }
  return profiles
}

// the Mac App Store profile for a Mac app, granting the entitlements it will be signed with
export function ensureMacAppStoreProfile(
  key: Key,
  bundleId: string,
  name: string,
  entitlements: Entitlements,
) {
  return ensureProfile(
    client(key),
    bundleId,
    name.replace(/[^A-Za-z0-9 ]/g, ' '),
    entitlements,
    'macos',
  )
}
