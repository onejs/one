import { oneError } from '../errors'
import { createNativeSecureStore } from './nativeSecureStore'
import type { SecureStoreOptions } from './types'

declare global {
  function __peachCall(
    op: 'linuxSecureStore',
    sync: 1,
    action: 'get' | 'set' | 'delete',
    service: string,
    key: string,
    value: string,
  ): string | null
  function __peachCall(
    op: 'linuxSecureStore',
    sync: 0,
    action: 'get' | 'set' | 'delete',
    service: string,
    key: string,
    value: string,
  ): Promise<string | null>
}

const codes = {
  get: 'E_SECURE_STORE_GET',
  set: 'E_SECURE_STORE_SET',
  delete: 'E_SECURE_STORE_DELETE',
} as const

type Action = keyof typeof codes

function failed(action: Action, sync: boolean, cause: unknown): never {
  const detail = cause instanceof Error ? cause.message : String(cause)
  throw oneError(
    codes[action],
    `SecureStore.${action}Item${sync ? 'Sync' : ''}: ${detail}`,
    { cause },
  )
}

function service(options: SecureStoreOptions) {
  if (options.requireAuthentication)
    throw new Error('requireAuthentication is unavailable on Linux')
  return options.keychainService ?? 'One.SecureStore'
}

async function run(action: Action, key: string, options: SecureStoreOptions, value = '') {
  try {
    return await __peachCall('linuxSecureStore', 0, action, service(options), key, value)
  } catch (error) {
    failed(action, false, error)
  }
}

function runSync(action: Action, key: string, options: SecureStoreOptions, value = '') {
  try {
    return __peachCall('linuxSecureStore', 1, action, service(options), key, value)
  } catch (error) {
    failed(action, true, error)
  }
}

const driver = {
  getItem: async (key: string, options: SecureStoreOptions) =>
    (await run('get', key, options)) ?? undefined,
  async setItem(key: string, value: string, options: SecureStoreOptions) {
    await run('set', key, options, value)
  },
  async deleteItem(key: string, options: SecureStoreOptions) {
    await run('delete', key, options)
  },
  getItemSync: (key: string, options: SecureStoreOptions) =>
    runSync('get', key, options) ?? undefined,
  setItemSync(key: string, value: string, options: SecureStoreOptions) {
    runSync('set', key, options, value)
  },
  deleteItemSync(key: string, options: SecureStoreOptions) {
    runSync('delete', key, options)
  },
}

export const SecureStore = createNativeSecureStore(() => driver)
