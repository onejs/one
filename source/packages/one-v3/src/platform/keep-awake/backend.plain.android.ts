import { callAndroidService } from '../androidService'
import { keepAwakeDefaultTag } from './validate'

function setEnabled(enabled: boolean, tag = keepAwakeDefaultTag) {
  return callAndroidService<void>('KeepAwake', 'setEnabled', { enabled, tag })
}

const backend = {
  isEnabled: () => callAndroidService<boolean>('KeepAwake', 'isEnabled'),
  setEnabled,
  activate: (tag: string) => setEnabled(true, tag),
  deactivate: (tag: string) => setEnabled(false, tag),
}

export function keepAwakeNative() {
  return backend
}
