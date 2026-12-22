import { Fragment, type ReactNode } from 'react'

export const Head = Object.assign((_props: { children?: ReactNode }) => null, {
  Provider: Fragment,
})

export function render(_element: ReactNode) {}

export function watchFile(_path: string) {}

export function getServerData(_key: string): undefined {
  return undefined
}

export function setServerData(_key: string, _value: unknown) {}

export async function setResponseHeaders(_update: (headers: Headers) => void) {}
