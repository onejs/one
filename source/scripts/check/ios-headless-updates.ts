// Run with Bun on macOS. Exercise the launcher's real signed records and disk
// state without the Nitro download bindings or the application's support folder.
import { execFileSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'

const source = readFileSync(
  join(import.meta.dir, '../../packages/peach-engine/core-abi/ios/OneV3Updates.swift'),
  'utf8',
)
const launcher = source
  .split('  static func addStagedListener')[0]
  .replace('import NitroModules', '')
  .replace('Promise<OneUpdatesFetchResult>?', 'Never?')
  .replace(
    'URL.applicationSupportDirectory',
    'URL(fileURLWithPath: CommandLine.arguments[1])',
  )
  .replace(
    /private static let config: Config\? = \{[\s\S]*?\}\(\)/,
    `
  static let key = Curve25519.Signing.PrivateKey()
  private static let config: Config? = Config(
    manifestURL: directory, version: "1", bundleIdentifier: "fixture", publicKey: key.publicKey,
    embeddedId: "embedded", embeddedDate: .distantPast, embeddedCreatedAt: "", moduleContract: nil)
  `,
  )

const work = mkdtempSync(join(tmpdir(), 'one-ota-'))
try {
  const file = join(work, 'main.swift')
  writeFileSync(
    file,
    launcher +
      String.raw`
  static func stage(_ day: Int) throws -> String {
    let id = UUID().uuidString.lowercased()
    let bytes = Data(id.utf8)
    let digest = hash(bytes)
    let manifest = try JSONSerialization.data(withJSONObject: [
      "format": "one-ios-source-v1", "id": id, "runtimeVersion": "1", "bundleIdentifier": "fixture",
      "createdAt": "2026-01-0\(day)T00:00:00.000Z", "assets": [],
      "launchAsset": ["path": "app.js", "hash": digest, "url": "assets/\(digest).js"]
    ])
    state.records[id] = Record(manifest: manifest, signature: try key.signature(for: manifest))
    try save(state)
    try bytes.write(to: bundleURL(id))
    return id
  }

  static func launch(headless: Bool) -> String? {
    resetForReload()
    state = State()
    return headless ? sourceForLaunch(headless: true) : sourceForLaunch()
  }

  static func check() throws {
    precondition(directory.deletingLastPathComponent().standardizedFileURL.path == CommandLine.arguments[1])
    let first = try stage(1)
    let background = launch(headless: true)
    precondition(launch(headless: false) == first, "headless exit blacklisted the staged update")
    precondition(background == nil && state.launching == first)
    markLaunchSuccessful()
    let second = try stage(2)
    precondition(launch(headless: true) == first && state.launching == nil)
    precondition(launch(headless: false) == second && state.launching == second)
    // No route confirmation. The next launch must still roll back.
    precondition(launch(headless: true) == first && state.failed[second] != nil)
    precondition(launch(headless: false) == first)
  }
}
try OneUpdatesLauncher.check()
`,
  )
  execFileSync(
    'xcrun',
    ['swift', '-module-cache-path', join(work, 'cache'), file, work],
    {
      stdio: 'inherit',
    },
  )
} finally {
  rmSync(work, { recursive: true, force: true })
}
