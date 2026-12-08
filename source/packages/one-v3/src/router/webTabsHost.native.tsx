import type { TabsHostProps } from './Tabs'
import type { ComponentType } from 'react'

export const WebTabsHost: (ComponentType<TabsHostProps> & { web: true }) | undefined =
  undefined
