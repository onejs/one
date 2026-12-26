import { Database } from 'bun:sqlite'
import { release } from 'node:os'
import { join } from 'node:path'
import { installDOMStorage } from '@one/runtime/core/web/dom-storage'
import { Personality, type PeachDevice } from '@one/runtime/web/coreContract'
import type { PlatformConstants } from '@one/runtime/native/hostCallContract'
import type { DeviceMetrics } from '@one/runtime/native/style-viewport'

export function desktopDevice(
  width: number,
  height: number,
  scale: number,
  dark: boolean,
): PeachDevice {
  return {
    personality: Personality.none,
    width,
    height,
    scale,
    dark,
    safeTop: 0,
    safeRight: 0,
    safeBottom: 0,
    safeLeft: 0,
    cornerRadii: [0, 0, 0, 0],
  }
}

export function desktopMetrics(
  width: number,
  height: number,
  scale: number,
  dark: boolean,
): DeviceMetrics {
  const window = { width, height, scale }
  return {
    window,
    screen: window,
    dark,
    fontScale: 1,
    safeArea: { top: 0, right: 0, bottom: 0, left: 0 },
    cornerRadii: [0, 0, 0, 0],
    contentSizeCategory: 0,
    isIPhoneX_deprecated: false,
  }
}

export function desktopHostCall(host: {
  systemName: 'Linux' | 'Windows'
  bundleURL: string
  call(op: string, ...args: unknown[]): unknown
  appState(): string
  deviceMetrics(): DeviceMetrics
}) {
  return (op: string, ...args: unknown[]) => {
    switch (op) {
      case 'measure': {
        const [node, callback] = args
        if (typeof callback === 'function')
          queueMicrotask(() => callback(host.call('uiMeasure', node)))
        return
      }
      case 'now':
        return Number(process.hrtime.bigint()) / 1e6
      case 'assetURL':
        return 'data:application/octet-stream;base64,' + args[1]
      case 'appState':
        return host.appState()
      case 'platformConstants': {
        const locale = new Intl.Locale(new Intl.DateTimeFormat().resolvedOptions().locale)
        return {
          interfaceIdiom: 'unknown',
          osVersion: release(),
          systemName: host.systemName,
          isTesting: false,
          isRTL: locale.getTextInfo().direction === 'rtl',
          isMacCatalyst: false,
          forceTouchAvailable: false,
        } satisfies PlatformConstants
      }
      case 'bundleURL':
        return host.bundleURL
      case 'deviceMetrics':
        return host.deviceMetrics()
      default:
        return host.call(op, ...args)
    }
  }
}

export function openDesktopStorage(directory: string) {
  const database = new Database(join(directory, 'storage.sqlite'))
  database.run(
    'create table if not exists storage (key text primary key, value text not null)',
  )
  const length = database.query<{ count: number }, []>(
    'select count(*) as count from storage',
  )
  const key = database.query<{ key: string }, [number]>(
    'select key from storage order by rowid limit 1 offset ?',
  )
  const get = database.query<{ value: string }, [string]>(
    'select value from storage where key = ?',
  )
  const set = database.query(
    'insert into storage (key, value) values (?, ?) on conflict (key) do update set value = excluded.value',
  )
  const remove = database.query('delete from storage where key = ?')
  installDOMStorage({
    length: () => length.get()?.count ?? 0,
    key: (index) => key.get(index)?.key ?? null,
    get: (name) => get.get(name)?.value ?? null,
    set: (name, value) => {
      set.run(name, value)
    },
    remove: (name) => {
      remove.run(name)
    },
    clear: () => {
      database.run('delete from storage')
    },
  })
  return database
}
