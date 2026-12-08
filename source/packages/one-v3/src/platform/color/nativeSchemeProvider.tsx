import { useLayoutEffect } from 'react'
import { SchemeContext, type Scheme, type SchemeProviderProps } from './schemeStore'

export function createNativeSchemeProvider(
  applyProvider: (force: Scheme | undefined, fallback: Scheme | undefined) => () => void,
) {
  return function SchemeProvider({
    children,
    defaultScheme,
    forceScheme,
  }: SchemeProviderProps) {
    useLayoutEffect(
      () => applyProvider(forceScheme, defaultScheme),
      [forceScheme, defaultScheme],
    )
    return <SchemeContext value={forceScheme}>{children}</SchemeContext>
  }
}
