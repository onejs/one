import { DomView } from '../web/DomView'
import { blurMaterial } from './normalize'
import type { BlurProps } from './types'

export function Blur({
  intensity = 50,
  tint = 'default',
  style,
  children,
  ...props
}: BlurProps) {
  const strength = Math.max(0, Math.min(1, intensity / 100))
  const { color, opacity, adaptive } = blurMaterial(tint)
  const alpha = strength * opacity
  return (
    <DomView
      {...props}
      style={style}
      baseStyle={{
        backdropFilter: `blur(${strength * 20}px)`,
        colorScheme: 'light dark',
        backgroundColor: adaptive
          ? `light-dark(rgba(255,255,255,${alpha}),rgba(0,0,0,${alpha}))`
          : `rgba(${color},${alpha})`,
      }}
    >
      {children}
    </DomView>
  )
}
