import { ProcessInfo } from 'one/macos/Foundation'
import { keepAwakeDefaultTag } from './validate'
import type { SDKHandle } from '../sdk/wire'

const tags = new Set<string>()
let activity: SDKHandle | undefined

function activate(tag: string) {
  activity ??= ProcessInfo.processInfo.beginActivity(
    ['idleDisplaySleepDisabled', 'idleSystemSleepDisabled'],
    'One.KeepAwake',
  )
  tags.add(tag)
}

function deactivate(tag: string) {
  if (activity && tags.size === 1 && tags.has(tag)) {
    ProcessInfo.processInfo.endActivity(activity)
    activity = undefined
  }
  tags.delete(tag)
}

const backend = {
  async isEnabled() {
    return tags.size > 0
  },
  async setEnabled(enabled: boolean) {
    if (enabled) activate(keepAwakeDefaultTag)
    else deactivate(keepAwakeDefaultTag)
  },
  async activate(tag: string) {
    activate(tag)
  },
  async deactivate(tag: string) {
    deactivate(tag)
  },
}

export function keepAwakeNative() {
  return backend
}
