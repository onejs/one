import { expect, test } from 'bun:test'

const calls: (readonly unknown[])[] = []
Object.assign(globalThis, {
  __peachCall: (...call: readonly unknown[]) => void calls.push(call),
  __peachCommit: () => 0,
})

const { createNativeCore } =
  await import('../../source/packages/one-runtime/src/core/ios/native-core')

test.each(['ios', 'android'] as const)(
  'on %s a button element is told by its node alone',
  (platform) => {
    const core = createNativeCore(platform)
    calls.length = 0
    core.configureButton!(7)
    expect(calls).toEqual([['systemButton', 7]])
  },
)
