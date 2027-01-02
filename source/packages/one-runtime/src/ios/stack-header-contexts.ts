import { createContext, useContext } from 'react'

export const HeaderHeightContext = createContext<number | undefined>(undefined)
export const HeaderShownContext = createContext(false)

export function useHeaderHeight() {
  return useContext(HeaderHeightContext) ?? 0
}

export const TabBarHeightContext = createContext(0)

export function useTabBarHeight() {
  return useContext(TabBarHeightContext)
}
