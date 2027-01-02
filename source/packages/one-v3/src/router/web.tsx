import { resolveHref } from './navigation'
import { router } from './routeContext'
import { mountWebApp, type CreateAppProps } from './webApp'
import type { Href } from './routeTypes'
import type { ReactNode } from 'react'

export function getURL() {
  return typeof window === 'undefined'
    ? (process.env.ONE_SERVER_URL ?? 'http://localhost')
    : window.location.origin
}

export function useHeaderHeight() {
  return 0
}

export function useTabBarHeight() {
  return 0
}

export function Head({ children }: { children?: ReactNode }) {
  return children
}

export function redirect(path: Href, status = 302) {
  if (typeof window !== 'undefined') {
    void router.navigate(path)
    return
  }
  if (![301, 302, 303, 307, 308].includes(status))
    throw new RangeError(`Invalid redirect status: ${status}`)
  return new Response(null, { status, headers: { location: resolveHref(path) } })
}

export function createApp(options: CreateAppProps) {
  return mountWebApp(options)
}

export async function createServerApp(
  options: CreateAppProps,
): Promise<ReturnType<typeof import('./serverDocument').createServerApp>> {
  const { createServerApp } = await import('./serverDocument')
  return createServerApp(options)
}

export async function setResponseHeaders(update: (headers: Headers) => void) {
  const context = await import('@one/bundler/request-context')
  context.setResponseHeaders(update)
}

export function getServerData(key: string) {
  if (typeof window === 'undefined') throw new Error('Cannot getServerData on the server')
  const data = globalThis.__one_server_context__?.postRenderData
  return data && Object.hasOwn(data, key) ? data[key] : undefined
}

export { setServerData, watchFile } from '@one/bundler/request-context'
export * from './index'
export * from '../commands'
export { render } from './webApp'
