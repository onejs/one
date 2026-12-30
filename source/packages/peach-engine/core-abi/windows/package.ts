import { existsSync } from 'node:fs'
import { mkdir, readdir, rename, writeFile } from 'node:fs/promises'
import { homedir } from 'node:os'
import { basename, dirname, join, relative, resolve } from 'node:path'
import { stageBuild } from '@one/bundler/host-files'
import { installVerifiedTarball } from '../../../one-native-engine/src/verifiedDownload'
import { extractZip, readZipFile } from '../build/zip'
import { windowsHostExecutable } from './runtime'
import type { OneNativeApp } from '@one/bundler/project-options'

// Microsoft's packaging and signing tools, for the many PCs without the Windows SDK
const tools = {
  version: '10.0.28000.3231',
  digest: '8a4264ae5b6294fbe74718f954fe276a5ee88c0df2b2483a6e5f53ce2be963d0',
  directory: 'bin/10.0.28000.0/x64',
  files: [
    'makeappx.exe',
    'appxpackaging.dll',
    'opcservices.dll',
    'Microsoft.Windows.Build.Appx.AppxPackaging.dll.manifest',
    'Microsoft.Windows.Build.Appx.OpcServices.dll.manifest',
    'signtool.exe',
    'signtool.exe.manifest',
    'appxsip.dll',
    'mssign32.dll',
    'wintrust.dll',
    'wintrust.dll.ini',
    'Microsoft.Windows.Build.Appx.AppxSip.dll.manifest',
    'Microsoft.Windows.Build.Signing.mssign32.dll.manifest',
    'Microsoft.Windows.Build.Signing.wintrust.dll.manifest',
  ],
}

async function packagingTools() {
  const home = process.env.ONE_HOME ?? join(homedir(), '.one')
  const root = join(home, 'windows-tools', tools.digest)
  const installedMarker = `${tools.directory}/makeappx.exe`
  if (!existsSync(join(root, installedMarker)))
    await installVerifiedTarball({
      url: `https://api.nuget.org/v3-flatcontainer/microsoft.windows.sdk.buildtools/${tools.version}/microsoft.windows.sdk.buildtools.${tools.version}.nupkg`,
      label: "Microsoft's packaging tools",
      destDir: root,
      installedMarker,
      digest: { algorithm: 'sha256', encoding: 'hex', value: tools.digest },
      async extractZip(file, directory) {
        using archive = readZipFile(file)
        extractZip(
          archive,
          directory,
          tools.files.map((name) => `${tools.directory}/${name}`),
        )
      },
    })
  return join(root, tools.directory)
}

function run(command: string[], env = process.env) {
  const result = Bun.spawnSync(command, { env, windowsHide: true })
  const output = result.stdout.toString() + result.stderr.toString()
  if (result.exitCode)
    throw new Error(`${basename(command[0] ?? '')} failed\n${output.trim()}`)
  return output
}

type Certificate = { subject: string; name: string; thumbprint: string; machine: boolean }

function signingCertificate(identity: string): Certificate {
  const script = `$ErrorActionPreference = 'Stop'
$found = foreach ($store in 'CurrentUser', 'LocalMachine') {
  Get-ChildItem "Cert:\\$store\\My" -CodeSigningCert | Where-Object { $_.HasPrivateKey -and $_.NotAfter -gt (Get-Date) } |
    Sort-Object NotAfter -Descending | ForEach-Object {
      @{ subject = $_.Subject; name = $_.GetNameInfo('SimpleName', $false); thumbprint = $_.Thumbprint; machine = $store -eq 'LocalMachine' }
    }
}
[Console]::OutputEncoding = [Text.Encoding]::UTF8
ConvertTo-Json -Compress -InputObject @($found)`
  const powershell = 'System32/WindowsPowerShell/v1.0/powershell.exe'
  const certificates: Certificate[] = JSON.parse(
    run(
      [
        join(process.env.SystemRoot ?? 'C:/Windows', powershell),
        '-NoProfile',
        '-NonInteractive',
        '-Command',
        script,
      ],
      // a newer PowerShell above this process would lend it modules it cannot load
      { ...process.env, PSModulePath: undefined },
    ),
  )
  const matches = certificates.filter(({ subject, name, thumbprint }) =>
    [subject, name, thumbprint, thumbprint.toLowerCase()].includes(identity),
  )
  const [certificate] = matches
  if (!certificate)
    throw new Error(
      `No code signing certificate named "${identity}" in the Windows certificate store. ${
        certificates.length
          ? 'It has ' + certificates.map(({ name }) => `"${name}"`).join(', ')
          : 'It has none'
      }`,
    )
  if (matches.some(({ subject }) => subject !== certificate.subject))
    throw new Error(
      `Several certificates are named "${identity}". Pass one's full subject: ${matches
        .map(({ subject }) => `"${subject}"`)
        .join(', ')}`,
    )
  return certificate
}

export type WindowsRelease = { version: string; certificate: Certificate; feed?: URL }

export function windowsRelease(
  version: string | undefined,
  identity: string | undefined,
  updateFeed: string | undefined,
): WindowsRelease | undefined {
  if (!version && !identity && !updateFeed) return
  if (!version || !identity)
    throw new Error('a Windows package needs --version and --signing-identity')
  if (
    !/^\d+\.\d+\.\d+$/.test(version) ||
    version.split('.').some((part) => Number(part) > 65535)
  )
    throw new Error('--version requires MAJOR.MINOR.PATCH, each up to 65535')
  const feed = updateFeed ? new URL(updateFeed) : undefined
  if (
    feed &&
    (feed.protocol !== 'https:' ||
      feed.username ||
      feed.password ||
      feed.search ||
      feed.hash ||
      !/\/[\w.-]+\.appinstaller$/.test(feed.pathname))
  )
    throw new Error('--update-feed requires an HTTPS URL ending in .appinstaller')
  return { version, certificate: signingCertificate(identity), feed }
}

const xml = (value: string) =>
  value.replace(/[&<>"]/g, (character) => `&#${character.charCodeAt(0)};`)

function appManifest(
  app: OneNativeApp & { displayName: string },
  identity: string,
  publisher: string,
  background: string,
) {
  const name = xml(app.displayName)
  return `<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10" xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10" xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities" IgnorableNamespaces="uap rescap">
  <Identity ${identity} ProcessorArchitecture="x64" />
  <Properties>
    <DisplayName>${name}</DisplayName>
    <PublisherDisplayName>${xml(publisher)}</PublisherDisplayName>
    <Logo>Assets\\50.png</Logo>
  </Properties>
  <Dependencies>
    <TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.19041.0" MaxVersionTested="10.0.26100.0" />
  </Dependencies>
  <Resources>
    <Resource Language="en-us" />
  </Resources>
  <Applications>
    <Application Id="App" Executable="${windowsHostExecutable}" EntryPoint="Windows.FullTrustApplication">
      <uap:VisualElements DisplayName="${name}" Description="${name}" BackgroundColor="${xml(background)}" Square150x150Logo="Assets\\150.png" Square44x44Logo="Assets\\44.png" />
    </Application>
  </Applications>
  <Capabilities>
    <rescap:Capability Name="runFullTrust" />
  </Capabilities>
</Package>
`
}

// one transparent pixel, for an app without an icon
const blankIcon = Buffer.from(
  'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAACklEQVR4nGMAAQAABQABDQottAAAAABJRU5ErkJggg==',
  'base64',
)

/** packages a built app as <name>.msix beside its folder, and as <name>.appinstaller with a feed.
 *  Windows installs the app from the second file, then reads it again when the app starts. */
export async function packageWindowsApp(
  root: string,
  folder: string,
  app: OneNativeApp & { displayName: string; ios: { bundleId: string } },
  { version, certificate, feed }: WindowsRelease,
) {
  const id = app.ios.bundleId
  if (!/^[A-Za-z0-9.-]{3,50}$/.test(id))
    throw new Error(
      `A Windows package name is 3 to 50 letters, digits, dots or dashes, not "${id}". Set native.app.ios.bundleId`,
    )
  const directory = await packagingTools()
  const output = dirname(folder)
  // an app name without a Latin letter or digit has no plain name
  const name = feed ? basename(feed.pathname, '.appinstaller') : app.name || id
  await stageBuild(output, 'merge-root', async (staged, scratch) => {
    const work = join(scratch, 'package')
    await mkdir(staged)
    const identity = `Name="${xml(id)}" Publisher="${xml(certificate.subject)}" Version="${version}.0"`
    const icon = app.icon ? resolve(root, app.icon.source) : blankIcon
    await mkdir(join(work, 'Assets'), { recursive: true })
    for (const size of [44, 50, 150])
      await writeFile(
        join(work, `Assets/${size}.png`),
        await new Bun.Image(icon).resize(size, size).png().bytes(),
      )
    await writeFile(join(work, 'app.json'), JSON.stringify({ name: app.displayName, id }))
    await writeFile(
      join(work, 'AppxManifest.xml'),
      appManifest(
        app,
        identity,
        certificate.name,
        app.icon?.backgroundColor ?? 'transparent',
      ),
    )
    const packaged = new Map<string, string>()
    for (const source of [folder, work])
      for (const entry of await readdir(source, { recursive: true, withFileTypes: true }))
        if (entry.isFile()) {
          const file = join(entry.parentPath, entry.name)
          packaged.set(relative(source, file), file)
        }
    const mapping = join(work, 'mapping.txt')
    await writeFile(
      mapping,
      '[Files]\n' +
        Array.from(packaged, ([path, file]) => `"${file}" "${path}"\n`).join(''),
    )
    const msix = join(work, `${name}.msix`)
    run([join(directory, 'makeappx.exe'), 'pack', '/o', '/f', mapping, '/p', msix])
    run([
      join(directory, 'signtool.exe'),
      'sign',
      ...['/fd', 'SHA256', '/sha1', certificate.thumbprint],
      ...(certificate.machine ? ['/sm'] : []),
      // a timestamp keeps the package valid after its certificate expires
      ...['/tr', 'http://timestamp.digicert.com', '/td', 'SHA256'],
      msix,
    ])
    await rename(msix, join(staged, `${name}.msix`))
    if (feed)
      await writeFile(
        join(staged, `${name}.appinstaller`),
        `<?xml version="1.0" encoding="utf-8"?>
<AppInstaller xmlns="http://schemas.microsoft.com/appx/appinstaller/2018" Uri="${xml(feed.href)}" Version="${version}.0">
  <MainPackage ${identity} ProcessorArchitecture="x64" Uri="${xml(new URL(`${name}.msix`, feed).href)}" />
  <UpdateSettings>
    <OnLaunch HoursBetweenUpdateChecks="0" />
    <AutomaticBackgroundTask />
  </UpdateSettings>
</AppInstaller>
`,
      )
  })
  return join(output, `${name}.msix`)
}
