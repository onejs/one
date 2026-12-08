import { valueBackends } from './transport-shared'
import type { PeachCore } from '../web/coreContract'
import type { ValueBackend } from './transport-shared'

export * from './transport-shared'

export function valueBackend(core: PeachCore): ValueBackend {
  const backend = valueBackends.get(core)
  if (!backend) throw new Error('this core has no value table')
  return backend
}
