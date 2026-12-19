#!/usr/bin/env bun
import { execFileSync } from 'node:child_process'
import { readdirSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { bunExecutable, bunEnvironment } from '@one/bundler/bun-process'
import { frameworkFile } from '@one/bundler/framework-files'
import { loadOneOptions } from '@one/bundler/project-options'
import { iosReleaseSelection, parseOneOptions } from '../../cli/cliArguments'
import { appStoreConnectKey } from './appStoreConnect'
import { writePlist } from './iosAppShell'
import { archiveIOSApp } from './iosArchive'
import { deployIOSApp, loadDeviceSigning, signIOSDeviceApp } from './iosDevice'
import { ensureIOSAppStoreProfiles } from './iosProvisioning'

const { values } = parseOneOptions('release', process.argv.slice(2))
const { build, device, profile } = iosReleaseSelection(values)

const root = resolve(values.root)
const output = resolve(values.out ?? 'dist/ios')
const { native } = await loadOneOptions(root)
const ios = native ? native.app?.ios : undefined
const requestedTeam = values['team-id'] ?? ios?.teamId
if (
  requestedTeam &&
  (!/^[A-Z0-9]{10}$/.test(requestedTeam) ||
    (ios && ios.teamId && ios.teamId !== requestedTeam))
)
  throw new Error(
    'pass --team-id or set native.app.ios.teamId to the matching Apple team ID',
  )
if (device && !ios?.bundleId)
  throw new Error('set native.app.ios.bundleId for direct installation')
if (values['expected-bundle-id'] && ios?.bundleId !== values['expected-bundle-id'])
  throw new Error(`the app manifest must build ${values['expected-bundle-id']}`)
const signing =
  device && ios?.bundleId
    ? loadDeviceSigning(device, ios.bundleId, requestedTeam, profile)
    : undefined
const team = signing?.team ?? requestedTeam
if (!team) throw new Error('pass --team-id or set native.app.ios.teamId')
const key = values['export-only'] || values.upload ? appStoreConnectKey() : undefined
const deviceApp = values['device-app']
  ? resolve(values['device-app'])
  : join(output, 'ios', 'PeachReactHost.app')
if (!values['device-app']) {
  execFileSync(
    bunExecutable,
    [
      join(frameworkFile('packages/peach-engine/core-abi/closure'), 'build.ts'),
      'ios',
      'react',
      'compiled',
    ],
    {
      stdio: 'inherit',
      env: {
        ...bunEnvironment(),
        PEACH_CLOSURE_OUT: output,
        PEACH_HOST_PROJECT_ROOT: root,
      },
      windowsHide: true,
    },
  )
}

if (signing) {
  const started = performance.now()
  const app = signIOSDeviceApp(deviceApp, output, build, signing)
  console.log(
    `iOS iphoneos: sign for device in ${((performance.now() - started) / 1000).toFixed(2)}s`,
  )
  if (values['prepare-device']) console.log(app)
  else await deployIOSApp(app, signing.bundleId, signing.device)
} else {
  const archive = await archiveIOSApp(root, deviceApp, output, build, team)
  console.log(archive)
  if (key) await exportArchive(archive, key, team)
}

async function exportArchive(
  archive: string,
  key: ReturnType<typeof appStoreConnectKey>,
  team: string,
) {
  const applications = join(archive, 'Products', 'Applications')
  const [app] = readdirSync(applications)
  if (!app) throw new Error(`${archive} holds no app`)
  const profiles = await ensureIOSAppStoreProfiles(join(applications, app), key)
  const signingCertificate = Object.values(profiles)[0]?.identity
  if (!signingCertificate)
    throw new Error('the archive has no matching Apple Distribution identity')
  const exportOptions = join(archive, '..', 'ExportOptions.plist')
  writePlist(exportOptions, {
    method: 'app-store-connect',
    destination: values.upload ? 'upload' : 'export',
    signingStyle: 'manual',
    signingCertificate,
    provisioningProfiles: Object.fromEntries(
      Object.entries(profiles).map(([bundleId, profile]) => [bundleId, profile.name]),
    ),
    teamID: team,
    manageAppVersionAndBuildNumber: false,
    // internal TestFlight builds cannot be attached to an App Store version
    testFlightInternalTestingOnly: !values['app-store'],
  })
  execFileSync(
    'xcodebuild',
    [
      '-exportArchive',
      '-archivePath',
      archive,
      '-exportPath',
      join(archive, '..', 'export'),
      '-exportOptionsPlist',
      exportOptions,
      '-authenticationKeyPath',
      key.file,
      '-authenticationKeyID',
      key.id,
      '-authenticationKeyIssuerID',
      key.issuer,
    ],
    { stdio: 'inherit', windowsHide: true },
  )
}
