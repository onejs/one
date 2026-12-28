import type { ReactNode } from 'react'

// fills the glass behind its children; the glass's zIndex keeps the layer inside it
export function GlassFallback({ children }: { children: ReactNode }) {
  if (children == null) return null
  return (
    <div
      aria-hidden
      style={{
        position: 'absolute',
        inset: 0,
        zIndex: -1,
        display: 'grid',
        overflow: 'hidden',
        borderRadius: 'inherit',
        pointerEvents: 'none',
      }}
    >
      {children}
    </div>
  )
}
