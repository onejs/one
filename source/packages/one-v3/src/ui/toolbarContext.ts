import { createContext } from 'react'
import type { ToolbarState } from './toolbarTypes'

// the bar or group an item sits in, which a Toggle inside a Toolbar reads too
export const ToolbarContext = createContext<ToolbarState | null>(null)
