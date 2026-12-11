import { useEffect, useLayoutEffect, useRef } from 'react'

const pulseDuration = 650

const shader = `
struct Glass {
  size: vec2f,
  progress: f32,
  tide: f32,
  pulseAge: f32,
}

@group(0) @binding(0) var<uniform> glass: Glass;

@vertex fn vertex(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let triangle = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
  return vec4f(triangle[i], 0, 1);
}

@fragment fn fragment(@builtin(position) pixel: vec4f) -> @location(0) vec4f {
  let uv = pixel.xy / glass.size;
  let aspect = glass.size.x / glass.size.y;
  let p = (uv - 0.5) * vec2f(aspect, 1.0);
  let edge = length(vec2f(max(abs(p.x) - (aspect - 1.0) * 0.5, 0.0), p.y));
  let aa = 1.0 / glass.size.y;
  let capsule = 1.0 - smoothstep(0.5 - aa, 0.5, edge);
  let rim = smoothstep(0.46, 0.49, edge);
  let innerEdge = 1.0 - smoothstep(0.0, 0.038, abs(edge - 0.425));

  let water = mix(vec3f(0.12, 0.16, 0.26), vec3f(0.045, 0.22, 0.28), glass.tide);
  let light = mix(vec3f(1.0, 0.78, 0.52), vec3f(0.52, 0.9, 0.92), glass.tide);
  let bentLight = 0.5 + 0.5 * cos(uv.x * 9.0 + p.y * 6.0 + edge * 20.0);
  let upper = 1.0 - smoothstep(0.04, 0.42, uv.y);
  let glint = upper * (
    0.46 * exp(-75.0 * (uv.x - 0.22) * (uv.x - 0.22))
    + 0.25 * exp(-160.0 * (uv.x - 0.81) * (uv.x - 0.81))
  );
  let age = glass.pulseAge;
  let sweepX = mix(-0.08, 1.08, age);
  let sweep = (1.0 - smoothstep(0.0, 0.14, abs(uv.x - sweepX)))
    * smoothstep(0.0, 0.12, age) * (1.0 - smoothstep(0.45, 1.0, age));
  let reflection = rim * (0.13 + glint + 0.28 * sweep)
    + innerEdge * (0.06 + 0.12 * bentLight + 0.17 * sweep * upper);
  let glassColor = mix(water, light, reflection);

  let railEnd = aspect * 0.5 - 0.28;
  let railStart = -railEnd;
  let railY = p.y - 0.34;
  let railDistance = length(vec2f(p.x - clamp(p.x, railStart, railEnd), railY));
  let rail = 1.0 - smoothstep(0.019 - aa, 0.019 + aa, railDistance);
  let end = mix(railStart, railEnd, glass.progress);
  let fillDistance = length(vec2f(p.x - clamp(p.x, railStart, end), railY));
  let fill = (1.0 - smoothstep(0.019 - aa, 0.019 + aa, fillDistance))
    * step(0.0001, glass.progress);

  let color = mix(mix(glassColor, water * 0.5, rail), light, fill);
  let alpha = capsule * max(0.52 + 0.22 * reflection, max(0.64 * rail, 0.92 * fill));
  return vec4f(color * alpha, alpha);
}
`

export function WaveGlass({
  wave,
  total,
  tide,
  active,
}: {
  wave: number
  total: number
  tide: number
  active: boolean
}) {
  const canvas = useRef<HTMLCanvasElement>(null)
  const state = useRef({ wave, total, tide, active: false, startedAt: -Infinity })
  const redraw = useRef<() => void>(null)

  useLayoutEffect(() => {
    const previous = state.current
    const startedAt = active
      ? !previous.active || previous.wave !== wave
        ? performance.now()
        : previous.startedAt
      : -Infinity
    state.current = { wave, total, tide, active, startedAt }
    redraw.current?.()
  }, [wave, total, tide, active])

  useEffect(() => {
    const element = canvas.current
    if (!element || !navigator.gpu) return
    let live = true
    let frame: number | undefined
    let device: GPUDevice | undefined
    let context: GPUCanvasContext | undefined
    let observer: ResizeObserver | undefined

    const dispose = () => {
      live = false
      redraw.current = null
      if (frame !== undefined) cancelAnimationFrame(frame)
      observer?.disconnect()
      context?.unconfigure()
      device?.destroy()
    }

    async function prepare(element: HTMLCanvasElement) {
      const adapter = await navigator.gpu.requestAdapter()
      if (!adapter || !live) return
      const gpu = await adapter.requestDevice()
      if (!live) {
        gpu.destroy()
        return
      }
      device = gpu
      const format = navigator.gpu.getPreferredCanvasFormat()
      const module = gpu.createShaderModule({ code: shader })
      const pipeline = await gpu.createRenderPipelineAsync({
        layout: 'auto',
        vertex: { module, entryPoint: 'vertex' },
        fragment: { module, entryPoint: 'fragment', targets: [{ format }] },
      })
      if (!live) return
      const surface = element.getContext('webgpu')
      if (!surface) throw new Error('WebGPU canvas unavailable')
      surface.configure({ device: gpu, format, alphaMode: 'premultiplied' })
      context = surface

      const values = new Float32Array(6)
      const uniform = gpu.createBuffer({
        size: values.byteLength,
        usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
      })
      const bindings = gpu.createBindGroup({
        layout: pipeline.getBindGroupLayout(0),
        entries: [{ binding: 0, resource: { buffer: uniform } }],
      })
      let width = 0
      let height = 0

      function schedule() {
        if (frame === undefined) frame = requestAnimationFrame(draw)
      }

      const draw = () => {
        frame = undefined
        if (!width || !height) return
        const { wave, total, tide, startedAt } = state.current
        const age = Math.min(1, (performance.now() - startedAt) / pulseDuration)
        values[0] = width
        values[1] = height
        values[2] = Math.min(1, Math.max(0, wave + 1) / Math.max(1, total))
        values[3] = Math.min(1, tide / Math.max(1, Math.floor((total - 1) / 2)))
        values[4] = age
        gpu.queue.writeBuffer(uniform, 0, values)
        const commands = gpu.createCommandEncoder()
        const pass = commands.beginRenderPass({
          colorAttachments: [
            {
              view: surface.getCurrentTexture().createView(),
              clearValue: [0, 0, 0, 0],
              loadOp: 'clear',
              storeOp: 'store',
            },
          ],
        })
        pass.setPipeline(pipeline)
        pass.setBindGroup(0, bindings)
        pass.draw(3)
        pass.end()
        gpu.queue.submit([commands.finish()])
        if (age < 1) schedule()
      }

      observer = new ResizeObserver(([entry]) => {
        const scale = Math.min(2, globalThis.devicePixelRatio)
        width = Math.round(entry.contentRect.width * scale)
        height = Math.round(entry.contentRect.height * scale)
        if (element.width !== width) element.width = width
        if (element.height !== height) element.height = height
        schedule()
      })
      observer.observe(element)
      redraw.current = schedule
    }

    void prepare(element).catch((error: unknown) => {
      if (!live) return
      dispose()
      console.error('Tidekeep wave glass failed', error)
    })
    return dispose
  }, [])

  return (
    <canvas
      ref={canvas}
      aria-hidden="true"
      style={{
        position: 'absolute',
        inset: 0,
        width: '100%',
        height: '100%',
        pointerEvents: 'none',
      }}
    />
  )
}
