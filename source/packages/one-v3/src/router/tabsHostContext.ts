import { createContext } from 'react'
import type { TabsHostProps } from './Tabs'
import type { ComponentType } from 'react'

// null selects the web renderer without importing it into the app shell.
export const TabsHostContext = /* @__PURE__ */ createContext<
  (ComponentType<TabsHostProps> & { web?: true }) | null | undefined
>(undefined)
