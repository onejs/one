import { useLayoutEffect } from 'react'
import {
  SchemeContext,
  type MetaThemeProps,
  type Scheme,
  type SchemeProviderProps,
} from './schemeStore'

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

// only a browser has a meta theme color
export function MetaTheme(_props: MetaThemeProps) {
  return null
}
