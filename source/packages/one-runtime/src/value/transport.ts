import { findWasmRuntime } from '../core/web/wasm-runtime'
import { valueBackends } from './transport-shared'
import { createWasmValueBackend } from './wasm'
import type { PeachCore } from '../web/coreContract'
import type { ValueBackend } from './transport-shared'

export * from './transport-shared'

export function valueBackend(core: PeachCore): ValueBackend {
  const existing = valueBackends.get(core)
  if (existing) return existing
  const abi = findWasmRuntime(core)
  if (!abi) throw new Error('this core has no value table')
  const backend = createWasmValueBackend(abi)
  valueBackends.set(core, backend)
  return backend
}
