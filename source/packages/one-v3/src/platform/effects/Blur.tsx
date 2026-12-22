import { DomView } from '../web/DomView'
import { blurMaterial } from './normalize'
import type { BlurProps } from './types'
import type { CSSProperties } from 'react'

export function Blur({
  intensity = 50,
  tint = 'default',
  children,
  ...props
}: BlurProps) {
  const strength = Math.max(0, Math.min(1, intensity / 100))
  const { color, opacity, adaptive } = blurMaterial(tint)
  const veil = adaptive
    ? `light-dark(rgba(255,255,255,${strength * opacity}),rgba(0,0,0,${strength * opacity}))`
    : `rgba(${color},${strength * opacity})`
  const background: CSSProperties = {
    position: 'absolute',
    inset: 0,
    pointerEvents: 'none',
    borderRadius: 'inherit',
    backdropFilter: `blur(${strength * 20}px)`,
    WebkitBackdropFilter: `blur(${strength * 20}px)`,
    colorScheme: 'light dark',
    backgroundColor: veil,
  }
  return (
    <DomView {...props}>
      <div aria-hidden style={background} />
      <div
        style={{
          position: 'relative',
          display: 'flex',
          flexDirection: 'column',
          flex: 1,
          minWidth: 0,
          minHeight: 0,
        }}
      >
        {children}
      </div>
    </DomView>
  )
}
