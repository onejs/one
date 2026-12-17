// Run with the runtime's pinned Bun. Pass a node_modules directory containing
// one, @one/native-compiler and @one/runtime-iphonesimulator-arm64.
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { cpSync, mkdtempSync, rmSync, statSync, symlinkSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { iosHostLinkVariants } from '../../packages/peach-engine/core-abi/build/ios-host-sources'

const host = await Bun.file(
  join(import.meta.dir, '../../packages/peach-engine/core-abi/ios/host.mm'),
).text()
assert.deepEqual(iosHostLinkVariants(host, [], []), [
  { requires: [], excludes: ['oneHeadless'], flags: [] },
  { requires: ['oneHeadless'], excludes: [], flags: ['-DPEACH_ONE_HEADLESS=1'] },
])

const modules = resolve(process.argv[2])
const compiler = join(modules, '@one/native-compiler/bin/one-native.js')
const root = mkdtempSync(join(tmpdir(), 'one-intents-'))
try {
  cpSync(join(import.meta.dir, 'fixtures/app-intents'), root, { recursive: true })
  symlinkSync(modules, join(root, 'node_modules'))
  const build = () =>
    execFileSync(process.execPath, [compiler, 'ios-simulator'], {
      cwd: root,
      stdio: 'inherit',
    })
  build()
  const output = join(root, '.one/native/ios-simulator')
  const bundle = join(output, 'IntentFixture.app')
  const metadata = join(bundle, 'Metadata.appintents/extract.actionsdata')
  const object = join(output, 'app-native/PeachApp.o')
  const compiled = statSync(object).mtimeMs
  const ids = execFileSync('plutil', [
    '-extract',
    'OneAppIntentIdentifiers',
    'json',
    '-o',
    '-',
    join(bundle, 'Info.plist'),
  ])
  assert.deepEqual(JSON.parse(ids.toString()), ['fixture.echo', 'fixture.show'])
  const checkActions = async () => {
    const { actions, autoShortcuts } = await Bun.file(metadata).json()
    assert.equal(actions.OneAppIntent0.openAppWhenRun, false)
    assert.equal(actions.OneAppIntent0.parameters[0].title.key, 'Text')
    assert.equal(actions.OneAppIntent1.openAppWhenRun, true)
    assert.equal(autoShortcuts.length, 2)
  }
  await checkActions()
  build()
  assert.equal(statSync(object).mtimeMs, compiled)
  rmSync(join(output, 'app-shell-intents/PeachApp.swiftconstvalues'))
  rmSync(metadata)
  build()
  assert.ok(statSync(object).mtimeMs > compiled)
  await checkActions()
} finally {
  rmSync(root, { recursive: true, force: true })
}
