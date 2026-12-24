// `irm https://onestack.dev/install.ps1 | iex` runs this in the caller's own session, so it
// throws rather than exits and keeps its variables inside one block
export function renderPowerShellInstallScript({
  origin,
  cliOrigin,
  channel,
}: {
  origin: string
  cliOrigin: string
  channel: string
}) {
  return `# One standalone binary installer for Windows x64
#
# Installs the standalone one.exe without Node, Bun, npm, or administrator rights.
#
# Install:
#   irm ${origin}/install.ps1 | iex
#
# Options, set before running:
#   $env:ONE_VERSION = '<version>'    install a specific version
#   $env:ONE_CHANNEL = '${channel}'      channel to track (preview or latest)
#   $env:ONE_CLI_PREFIX = '...'       choose the user-writable prefix (default: ~\\.local)
#   $env:ONE_NO_MODIFY_PATH = '1'     do not update your user PATH

& {
  $ErrorActionPreference = 'Stop'
  [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

  $arch = if ($env:PROCESSOR_ARCHITEW6432) { $env:PROCESSOR_ARCHITEW6432 } else { $env:PROCESSOR_ARCHITECTURE }
  if ($arch -ne 'AMD64') { throw 'one on Windows currently supports x64' }

  $release = if ($env:ONE_CLI_ORIGIN) { $env:ONE_CLI_ORIGIN } else { '${cliOrigin}' }
  $channel = if ($env:ONE_CHANNEL) { $env:ONE_CHANNEL } else { '${channel}' }
  $prefix = if ($env:ONE_CLI_PREFIX) { $env:ONE_CLI_PREFIX } else { Join-Path $env:USERPROFILE '.local' }
  $bin = Join-Path $prefix 'bin'
  $cli = Join-Path $bin 'one.exe'
  $web = New-Object Net.WebClient

  $version = $env:ONE_VERSION
  # a release reaches Windows after the other platforms, so Windows has a channel of its own
  if (-not $version -or $version -eq 'latest') { $version = $web.DownloadString("$release/channels/$channel-windows-x64").Trim() }
  if ($version -notmatch '^[0-9]+\\.[0-9]+\\.[0-9]+(-[0-9A-Za-z.-]+)?$') {
    throw "ONE_VERSION must be 'latest' or a semantic version (got $version)"
  }

  Write-Host ''
  Write-Host 'one installer'
  Write-Host ''
  Write-Host '  platform: Windows x64'
  Write-Host "  version:  $version"
  Write-Host "  command:  $cli"
  Write-Host ''
  Write-Host 'Downloading the standalone one executable...'
  New-Item -ItemType Directory -Force $bin | Out-Null
  $download = Join-Path $bin "one-$([Guid]::NewGuid().ToString('N')).exe"
  try {
    $artifact = "$release/$version/one-windows-x64.exe"
    $web.DownloadFile($artifact, $download)
    $expected = $web.DownloadString("$artifact.sha256").Trim()
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $download).Hash -ne $expected) {
      throw 'downloaded executable failed checksum verification'
    }
    $reported = & $download --version
    if ($reported -ne "one v$version") { throw "expected 'one v$version', got '$reported'" }
    # Windows renames a running executable but never replaces it
    if (Test-Path -LiteralPath $cli) { Move-Item -Force -LiteralPath $cli "$cli.old" }
    Move-Item -LiteralPath $download $cli
  } finally {
    if (Test-Path -LiteralPath $download) { Remove-Item -Force -LiteralPath $download }
  }

  $onPath = ($env:Path -split ';') -contains $bin
  if (-not $onPath -and $env:ONE_NO_MODIFY_PATH -ne '1') {
    # read the unexpanded value: writing back an expanded PATH would freeze its variables
    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment', $true)
    $path = [string]$key.GetValue('Path', '', 'DoNotExpandEnvironmentNames')
    if (($path -split ';') -notcontains $bin) {
      $key.SetValue('Path', (@($bin) + ($path -split ';' | Where-Object { $_ }) -join ';'), 'ExpandString')
      # a change made through .NET tells running programs to read the environment again
      [Environment]::SetEnvironmentVariable('ONE_INSTALL', $null, 'User')
      Write-Host "Added $bin to your user PATH"
    }
    $key.Close()
    $env:Path = "$bin;$env:Path"
  }

  Write-Host ''
  Write-Host "Installed $reported at $cli"
  Write-Host ''
  Write-Host 'Next steps:'
  Write-Host '  one create my-app; cd my-app; one dev'
  Write-Host '  one upgrade          # update to the latest release'
  Write-Host '  Agent skill:         ${origin}/skill.md'
  Write-Host ''
}
`
}
