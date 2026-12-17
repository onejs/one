// bun source/scripts/check/ios-intent-delivery.ts (macOS)
import { mock } from 'bun:test'
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { mkdtempSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'

const completed: unknown[][] = []
mock.module('../../packages/one-v3/src/platform/serviceDriver.native', () => ({
  isIOS: () => true,
  isAndroid: () => false,
  createNativeService: () => ({
    addInvocationListener: () => () => {},
    claimPending: () => [{ executionId: 'a', text: 'echo' }, { executionId: 'b' }],
    complete: (...args: unknown[]) => completed.push(args),
  }),
}))
const { AppIntents } =
  await import('../../packages/one-v3/src/platform/app-intents/index.native')
const handler = (text: string | null) => {
  if (!text) throw new Error('missing')
  return text
}
const remove = AppIntents.defineAction('echo', handler)
await Bun.sleep(0)
assert.deepEqual(completed, [
  ['a', true, 'echo'],
  ['b', false, 'missing'],
])
remove()
AppIntents.defineAction('echo', handler)
remove()
assert.throws(() => AppIntents.defineAction('echo', handler), /already defined/)

// Run the coordinator with just the generated Nitro types and bundle IDs stubbed.
// Block the main queue across a deadline so the timer cannot win by scheduling.
const work = mkdtempSync(join(tmpdir(), 'one-intent-'))
try {
  const source = await Bun.file(
    join(
      import.meta.dir,
      '../../packages/one-v3/native/apple/ios/Nitro/HybridOneAppIntents.swift',
    ),
  ).text()
  const main = join(work, 'main.swift')
  await Bun.write(
    main,
    source
      .replace(
        'import NitroModules',
        `
struct AppIntentInvocation { let executionId, identifier: String; let text: String? }
protocol HybridOneAppIntentsSpec {}
func oneNativeError(_ code: String, _ message: String) -> Error { NSError(domain: code, code: 2) }
`,
      )
      .replace(/Bundle.main.object.+/, '["echo", "missing"]')
      .replace('TimeInterval = 20', 'TimeInterval = 0.1') +
      `
let host = OneAppIntentsCoordinator.shared
var starts = 0, results = [String](), ids = [String]()
for text in ["first", "second"] {
  host.perform(identifier: "echo", text: text) { value, _ in
    precondition(value == text)
    results.append(text)
  }
}
DispatchQueue.main.async {
  host.register { starts += 1 }
  precondition(starts == 1, "pending execution failed to start host")
  _ = try! host.addListener("echo") { ids.append($0.executionId) }
  let requests = try! host.claimPending("echo")
  precondition(requests.count == 2 && ids.isEmpty)
  precondition((try! host.claimPending("echo")).isEmpty)
  for request in requests.reversed() {
    host.complete(request.executionId, success: true, output: request.text!)
    host.complete(request.executionId, success: false, output: "duplicate")
  }
  host.perform(identifier: "missing", text: nil) { _, error in
    precondition(error?.code == 1)
    results.append("missing")
  }
  host.perform(identifier: "echo", text: nil) { _, error in
    precondition(error?.code == 1)
    results.append("late")
  }
  DispatchQueue.main.async {
    precondition(ids.count == 1 && (try! host.claimPending("echo")).isEmpty)
    host.perform(identifier: "echo", text: "queued") { _, error in
      precondition(error?.code == 1)
      results.append("queued")
    }
    Thread.sleep(forTimeInterval: 0.2)
    precondition((try! host.claimPending("missing")).isEmpty, "claimed expired invocation")
    host.complete(ids[0], success: true, output: "late")
  }
}
RunLoop.main.run(until: Date().addingTimeInterval(0.5))
precondition(ids.count == 1, "delivered a request that expired on the main queue")
precondition(results.sorted() == ["first", "late", "missing", "queued", "second"])
`,
  )
  execFileSync('xcrun', ['swift', '-module-cache-path', work, main], { stdio: 'inherit' })
} finally {
  rmSync(work, { recursive: true, force: true })
}
