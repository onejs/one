'use client'

import { Canvas, Drawing, Shader } from 'one/ui'
import { useEffect, useRef, useState } from 'react'
import { DemoShell } from './DemoShell'

export function ShaderCanvasDemo() {
  const [speed, setSpeed] = useState(1.0)
  const [hue, setHue] = useState(0.58)
  const [rings, setRings] = useState(5)
  const fallbackCanvasRef = useRef<HTMLCanvasElement>(null)

  useEffect(() => {
    const canvas = fallbackCanvasRef.current
    if (!canvas) return
    const ctx = canvas.getContext('2d')
    if (!ctx) return
    let raf = 0
    const start = performance.now()
    const render = (now: number) => {
      const t = ((now - start) / 1000) * speed
      const w = canvas.width
      const h = canvas.height
      const grad = ctx.createLinearGradient(0, 0, w, h)
      const h1 = Math.round((((hue * 360 + t * 24) % 360) + 360) % 360)
      const h2 = (h1 + 55) % 360
      const h3 = (h1 + 125) % 360
      grad.addColorStop(0, `hsl(${h1}, 78%, 48%)`)
      grad.addColorStop(0.5, `hsl(${h2}, 82%, 42%)`)
      grad.addColorStop(1, `hsl(${h3}, 76%, 32%)`)
      ctx.fillStyle = grad
      ctx.fillRect(0, 0, w, h)
      ctx.globalAlpha = 0.28
      for (let i = 0; i < rings; i++) {
        const cx = w * (0.5 + 0.28 * Math.sin(t * 0.9 + i * 1.1))
        const cy = h * (0.5 + 0.24 * Math.cos(t * 0.7 + i * 1.4))
        const r = 34 + i * 18 + Math.sin(t * 1.4 + i) * 8
        ctx.beginPath()
        ctx.arc(cx, cy, r, 0, Math.PI * 2)
        ctx.strokeStyle = '#ffffff'
        ctx.lineWidth = 1.5
        ctx.stroke()
      }
      ctx.globalAlpha = 1
      raf = requestAnimationFrame(render)
    }
    raf = requestAnimationFrame(render)
    return () => cancelAnimationFrame(raf)
  }, [speed, hue, rings])

  return (
    <DemoShell
      title="Live WGSL Shader and 2D Canvas"
      note="Drag sliders to update shader uniforms and Skia/Canvas2D geometry at 60 fps"
    >
      <div
        style={{
          display: 'grid',
          gridTemplateColumns: 'repeat(auto-fit, minmax(240px, 1fr))',
          gap: 16,
        }}
      >
        <div style={{ display: 'flex', flexDirection: 'column', gap: 8 }}>
          <span style={{ fontSize: 13, fontWeight: 600, color: 'var(--color11)' }}>
            One.UI.Shader (WGSL)
          </span>
          <div style={{ borderRadius: 12, overflow: 'hidden', height: 156, position: 'relative' }}>
            <Shader
              animated
              uniforms={{ uSpeed: speed, uHue: hue }}
              style={{ width: '100%', height: 156, display: 'block' }}
              fallback={
                <canvas
                  ref={fallbackCanvasRef}
                  width={360}
                  height={156}
                  style={{ width: '100%', height: 156, display: 'block' }}
                />
              }
              source={`
                fn shade(uv: vec2f) -> vec4f {
                  let t = uniforms.time * uniforms.uSpeed;
                  let wave = sin(uv.x * 6.0 + t) * cos(uv.y * 5.0 - t * 0.8);
                  let r = 0.5 + 0.42 * cos(6.2831 * (uniforms.uHue + uv.x * 0.35 + wave * 0.14));
                  let g = 0.5 + 0.42 * cos(6.2831 * (uniforms.uHue + 0.33 + uv.y * 0.3 + wave * 0.14));
                  let b = 0.5 + 0.42 * cos(6.2831 * (uniforms.uHue + 0.67 + wave * 0.18));
                  return vec4f(r, g, b, 1.0);
                }
              `}
            />
          </div>
        </div>

        <div style={{ display: 'flex', flexDirection: 'column', gap: 8 }}>
          <span style={{ fontSize: 13, fontWeight: 600, color: 'var(--color11)' }}>
            One.UI.Canvas (2D Drawing)
          </span>
          <div
            style={{
              borderRadius: 12,
              overflow: 'hidden',
              height: 156,
              background: '#111318',
              display: 'flex',
              alignItems: 'center',
              justifyContent: 'center',
            }}
          >
            <Canvas
              width={280}
              height={156}
              draw={(canvas) => {
                const bg = Drawing.Paint()
                bg.setShader(
                  Drawing.Shader.MakeLinearGradient(
                    { x: 0, y: 0 },
                    { x: 280, y: 156 },
                    [Drawing.Color('#141722'), Drawing.Color('#1f2436')],
                    null,
                    Drawing.TileMode.Clamp,
                  ),
                )
                canvas.drawRect(Drawing.XYWHRect(0, 0, 280, 156), bg)
                for (let i = 0; i < rings; i++) {
                  const stroke = Drawing.Paint()
                  stroke.setStyle(Drawing.PaintStyle.Stroke)
                  stroke.setStrokeWidth(2)
                  stroke.setColor(Drawing.Color(i % 2 === 0 ? '#eab308' : '#7ee7c7'))
                  const pad = 12 + i * 10
                  canvas.drawRRect(
                    Drawing.RRectXY(
                      Drawing.XYWHRect(pad, pad * 0.65, 280 - pad * 2, 156 - pad * 1.3),
                      16,
                      16,
                    ),
                    stroke,
                  )
                }
              }}
            />
          </div>
        </div>
      </div>

      <div
        style={{
          display: 'grid',
          gridTemplateColumns: 'repeat(auto-fit, minmax(150px, 1fr))',
          gap: 14,
        }}
      >
        <label
          style={{
            display: 'flex',
            flexDirection: 'column',
            gap: 4,
            fontSize: 12.5,
            color: 'var(--color10)',
          }}
        >
          <span>Speed ({speed.toFixed(1)}x)</span>
          <input
            type="range"
            min={0}
            max={3}
            step={0.1}
            value={speed}
            onChange={(e) => setSpeed(Number(e.target.value))}
          />
        </label>
        <label
          style={{
            display: 'flex',
            flexDirection: 'column',
            gap: 4,
            fontSize: 12.5,
            color: 'var(--color10)',
          }}
        >
          <span>Palette hue ({Math.round(hue * 360)}°)</span>
          <input
            type="range"
            min={0}
            max={1}
            step={0.02}
            value={hue}
            onChange={(e) => setHue(Number(e.target.value))}
          />
        </label>
        <label
          style={{
            display: 'flex',
            flexDirection: 'column',
            gap: 4,
            fontSize: 12.5,
            color: 'var(--color10)',
          }}
        >
          <span>Canvas rings ({rings})</span>
          <input
            type="range"
            min={2}
            max={7}
            step={1}
            value={rings}
            onChange={(e) => setRings(Number(e.target.value))}
          />
        </label>
      </div>
    </DemoShell>
  )
}
