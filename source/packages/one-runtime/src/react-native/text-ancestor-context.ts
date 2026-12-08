import { createContext } from 'react'

// one context. upstream TextAncestorContext.js would create another, and
// react-strict-dom reads the deep import while Text provides this object.
export const TextAncestorContext = createContext(false)
TextAncestorContext.displayName = 'TextAncestorContext'
