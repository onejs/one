import { readHandle } from '@one/runtime/core/web/handle'
import {
  type PeachNode,
  type PeachResource,
  type PeachSurface,
  type PolylineProps,
} from '@one/runtime/web/coreContract'
import { decodeNativeText } from '@one/runtime/web/wasm-memory'
import { createWasmCore } from '../../../one-runtime/src/web/standalone-wasm-link'
import { vectorSvg } from '../vector/dom'
import { polylineSvg } from './polyline-svg'
import type { WasmAbi } from '@one/runtime/web/wasm-core'

// the light web's tier 2: the Skia-free core (the closure's `light` wasm)
// lays out and scrolls, and each frame hands over a display list
// (peach_core_light.h) that WebGPU composes. text is the browser's: each text
// node is an element inside the `<canvas layoutsubtree>`, copied into a texture
// once the browser has painted it (HTML-in-canvas). each image is a texture of
// the bitmap the browser decoded.

declare global {
  interface GPUQueue {
    copyElementImageToTexture(
      source: { source: Element },
      destination: { destination: GPUTexelCopyTextureInfo },
    ): void
  }
  interface HTMLCanvasElement {
    layoutSubtree: boolean
  }
}

const ITEM_BYTES = 104
const Op = {
  fill: 1,
  text: 2,
  clip: 3,
  unclip: 4,
  image: 5,
  drop: 6,
  tint: 7,
  polyline: 8,
  vector: 9,
} as const
// rect, color, mode, texture extent and repeat, in floats
const INSTANCE_FLOATS = 12

type Item = {
  op: number
  resource: PeachResource
  node: PeachNode
  x: number
  y: number
  width: number
  height: number
  color: [number, number, number, number]
  fontSize: number
  repeatX: number
  repeatY: number
}

type Text = {
  element: HTMLElement
  key: string
  width: number
  height: number
  // the texture holds the element's current rendering
  current: boolean
  texture?: GPUTexture
  group?: GPUBindGroup
  // texture coordinates of the element's extent
  u: number
  v: number
}

// mode 0 fills with the color, 1 draws a texture times the color, 2 tints: the
// color where the texture is opaque. repeat samples with the repeating sampler
const SHADER = `@group(0)@binding(0)var<uniform>v:vec2f;@group(0)@binding(1)var c:sampler;@group(0)@binding(2)var r:sampler;@group(1)@binding(0)var img:texture_2d<f32>;struct O{@builtin(position)p:vec4f,@location(0)c:vec4f,@location(1)u:vec2f,@location(2)m:f32,@location(3)r:f32}@vertex fn vs(@builtin(vertex_index)i:u32,@location(0)b:vec4f,@location(1)k:vec4f,@location(2)e:vec4f)->O{let q=vec2f(f32(i&1u),f32(i>>1u));let p=b.xy+q*b.zw;return O(vec4f(p.x/v.x*2-1,1-p.y/v.y*2,0,1),k,q*e.yz,e.x,e.w);}@fragment fn fs(a:O)->@location(0)vec4f{let s=select(textureSample(img,c,a.u),textureSample(img,r,a.u),a.r>0);let k=select(select(a.c,a.c*s,a.m>0),vec4f(a.c.rgb,a.c.a*s.a),a.m>1);return vec4f(k.rgb*k.a,k.a);}`

const css = (color: readonly number[]) =>
  `rgba(${color
    .slice(0, 3)
    .map((channel) => Math.round(channel * 255))
    .join(',')},${color[3]})`

function lightPainter(canvas: HTMLCanvasElement, device: GPUDevice, scale: number) {
  return (abi: WasmAbi) => {
    const { core, scratch } = abi
    const context = canvas.getContext('webgpu')
    if (!context) throw new Error('WebGPU canvas unavailable')
    const format = navigator.gpu.getPreferredCanvasFormat()
    context.configure({ device, format, alphaMode: 'premultiplied' })
    const module = device.createShaderModule({ code: SHADER })
    const blend = { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' } as const
    const pipeline = device.createRenderPipeline({
      layout: 'auto',
      vertex: {
        module,
        entryPoint: 'vs',
        buffers: [
          {
            arrayStride: INSTANCE_FLOATS * 4,
            stepMode: 'instance',
            attributes: [0, 1, 2].map((location) => ({
              shaderLocation: location,
              offset: location * 16,
              format: 'float32x4' as const,
            })),
          },
        ],
      },
      fragment: {
        module,
        entryPoint: 'fs',
        targets: [{ format, blend: { color: blend, alpha: blend } }],
      },
      primitive: { topology: 'triangle-strip' },
    })
    const uniform = device.createBuffer({
      size: 16,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    })
    device.queue.writeBuffer(
      uniform,
      0,
      new Float32Array([canvas.width / scale, canvas.height / scale, 0, 0]),
    )
    const viewGroup = device.createBindGroup({
      layout: pipeline.getBindGroupLayout(0),
      entries: [
        { binding: 0, resource: { buffer: uniform } },
        ...(['clamp-to-edge', 'repeat'] as const).map((mode, index) => ({
          binding: index + 1,
          resource: device.createSampler({
            magFilter: 'linear',
            minFilter: 'linear',
            addressModeU: mode,
            addressModeV: mode,
          }),
        })),
      ],
    })
    const imageGroup = (texture: GPUTexture) =>
      device.createBindGroup({
        layout: pipeline.getBindGroupLayout(1),
        entries: [{ binding: 0, resource: texture.createView() }],
      })
    // copies need COPY_DST and RENDER_ATTACHMENT
    const texture = (size: number[]) =>
      device.createTexture({
        size,
        format: 'rgba8unorm',
        usage:
          GPUTextureUsage.COPY_DST |
          GPUTextureUsage.TEXTURE_BINDING |
          GPUTextureUsage.RENDER_ATTACHMENT,
      })
    const blankGroup = imageGroup(texture([1, 1]))
    const images = new Map<PeachResource, [GPUTexture, GPUBindGroup]>()
    let instances = device.createBuffer({
      size: 64 * INSTANCE_FLOATS * 4,
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    })
    const texts = new Map<PeachNode, Text>()
    let items: Item[] = []

    const display = (surface: PeachSurface) => {
      abi.ok('peach_light_display', core, surface, scratch, scratch + 4)
      const view = abi.view()
      const pointer = view.getUint32(scratch, true)
      const count = view.getUint32(scratch + 4, true)
      const list: Item[] = []
      for (let index = 0; index < count; index++) {
        const at = pointer + index * ITEM_BYTES
        const lane = (offset: number) => view.getFloat64(at + offset, true)
        list.push({
          op: view.getUint32(at, true),
          resource: view.getUint32(at + 4, true),
          node: readHandle(view, at + 8),
          x: lane(16),
          y: lane(24),
          width: lane(32),
          height: lane(40),
          color: [lane(48), lane(56), lane(64), lane(72)],
          fontSize: lane(80),
          repeatX: lane(88),
          repeatY: lane(96),
        })
      }
      return list
    }
    const textOf = (node: PeachNode) => {
      abi.ok('peach_light_text', core, BigInt(node), scratch, scratch + 4)
      const view = abi.view()
      const pointer = view.getUint32(scratch, true)
      const length = view.getUint32(scratch + 4, true)
      return decodeNativeText(abi.bytes().subarray(pointer, pointer + length))
    }
    const lineOf = (node: PeachNode): PolylineProps => {
      abi.ok('peach_polyline_read', core, BigInt(node), scratch)
      const view = abi.view()
      const lane = (offset: number) => view.getFloat64(scratch + offset, true)
      const cap = ([0, 1, 2] as const)[view.getUint32(scratch + 40, true)]
      const join = ([0, 1, 2] as const)[view.getUint32(scratch + 44, true)]
      if (cap === undefined || join === undefined)
        throw new Error('invalid committed polyline')
      const pointer = view.getUint32(scratch + 72, true),
        count = view.getUint32(scratch + 76, true)
      return {
        color: [lane(0), lane(8), lane(16), lane(24)],
        width: lane(32),
        cap,
        join,
        miterLimit: lane(48),
        trimStart: lane(56),
        trimEnd: lane(64),
        points: Array.from({ length: count }, (_, index) => ({
          x: view.getFloat64(pointer + index * 16, true),
          y: view.getFloat64(pointer + index * 16 + 8, true),
        })),
      }
    }
    const vectorOf = (node: PeachNode) => {
      abi.ok('peach_vector_read', core, BigInt(node), scratch, scratch + 4, scratch + 8)
      const view = abi.view()
      const pointer = view.getUint32(scratch, true)
      const length = view.getUint32(scratch + 4, true)
      return {
        record: abi.bytes().slice(pointer, pointer + length),
        revision: view.getBigUint64(scratch + 8, true),
      }
    }
    // one element per text node, restyled when its text or box changes
    const syncTexts = () => {
      const seen = new Set<PeachNode>()
      for (const item of items) {
        if (item.op !== Op.text && item.op !== Op.polyline && item.op !== Op.vector)
          continue
        seen.add(item.node)
        const line = item.op === Op.polyline ? lineOf(item.node) : null
        const vector = item.op === Op.vector ? vectorOf(item.node) : null
        let left = 0,
          top = 0
        if (line) {
          const pad = line.width * Math.max(line.miterLimit, 1)
          let right = -Infinity,
            bottom = -Infinity
          left = Infinity
          top = Infinity
          for (const point of line.points) {
            left = Math.min(left, point.x)
            top = Math.min(top, point.y)
            right = Math.max(right, point.x)
            bottom = Math.max(bottom, point.y)
          }
          left -= pad
          top -= pad
          item.width = right + pad - left
          item.height = bottom + pad - top
          item.x += left
          item.y += top
        }
        const value = vector
          ? String(vector.revision)
          : line
            ? JSON.stringify(line)
            : textOf(item.node)
        const key = [value, item.width, item.height, item.fontSize, ...item.color].join(
          '\u0000',
        )
        let text = texts.get(item.node)
        if (!text) {
          const element = document.createElement('div')
          canvas.append(element)
          text = { element, key: '', width: 0, height: 0, current: false, u: 1, v: 1 }
          texts.set(item.node, text)
        }
        if (text.key === key) continue
        text.key = key
        text.current = false
        text.width = item.width
        text.height = item.height
        text.element.style.cssText = `position:absolute;left:0;top:0;margin:0;display:block;white-space:pre-wrap;overflow-wrap:break-word;width:${item.width}px;height:${item.height}px;font-size:${item.fontSize}px;color:${css(item.color)}`
        if (vector) text.element.replaceChildren(vectorSvg(vector.record))
        else if (line) {
          const svg = polylineSvg(line)
          svg.style.left = `${-left}px`
          svg.style.top = `${-top}px`
          text.element.replaceChildren(svg)
        } else text.element.textContent = value
      }
      for (const [node, text] of texts) {
        if (seen.has(node)) continue
        text.element.remove()
        text.texture?.destroy()
        texts.delete(node)
      }
    }
    const draw = () => {
      const data = new Float32Array(Math.max(items.length, 1) * INSTANCE_FLOATS)
      items.forEach((item, index) => {
        const text =
          item.op === Op.text || item.op === Op.polyline || item.op === Op.vector
            ? texts.get(item.node)
            : undefined
        const image = item.op === Op.image || item.op === Op.tint
        data.set(
          [
            item.x,
            item.y,
            item.width,
            item.height,
            ...(text ? [1, 1, 1, 1] : item.color),
            item.op === Op.tint ? 2 : text || image ? 1 : 0,
            image ? item.repeatX || 1 : (text?.u ?? 0),
            image ? item.repeatY || 1 : (text?.v ?? 0),
            item.repeatX ? 1 : 0,
          ],
          index * INSTANCE_FLOATS,
        )
      })
      if (data.byteLength > instances.size) {
        instances.destroy()
        instances = device.createBuffer({
          size: data.byteLength * 2,
          usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
        })
      }
      device.queue.writeBuffer(instances, 0, data)
      const encoder = device.createCommandEncoder()
      const pass = encoder.beginRenderPass({
        colorAttachments: [
          {
            view: context.getCurrentTexture().createView(),
            loadOp: 'clear',
            clearValue: { r: 0, g: 0, b: 0, a: 0 },
            storeOp: 'store',
          },
        ],
      })
      pass.setPipeline(pipeline)
      pass.setBindGroup(0, viewGroup)
      pass.setVertexBuffer(0, instances)
      const full = { left: 0, top: 0, right: canvas.width, bottom: canvas.height }
      const clips = [full]
      const scissor = () => {
        const clip = clips.at(-1)!
        pass.setScissorRect(
          clip.left,
          clip.top,
          Math.max(clip.right - clip.left, 0),
          Math.max(clip.bottom - clip.top, 0),
        )
      }
      items.forEach((item, index) => {
        if (item.op === Op.clip) {
          const outer = clips.at(-1)!
          clips.push({
            left: Math.max(outer.left, Math.round(item.x * scale)),
            top: Math.max(outer.top, Math.round(item.y * scale)),
            right: Math.min(outer.right, Math.round((item.x + item.width) * scale)),
            bottom: Math.min(outer.bottom, Math.round((item.y + item.height) * scale)),
          })
          return scissor()
        }
        if (item.op === Op.unclip) {
          clips.pop()
          return scissor()
        }
        if (
          item.op === Op.text ||
          item.op === Op.polyline ||
          item.op === Op.vector ||
          item.op === Op.image ||
          item.op === Op.tint
        ) {
          const group =
            item.op === Op.text || item.op === Op.polyline
              ? texts.get(item.node)?.group
              : images.get(item.resource)?.[1]
          // the browser has not painted this text yet
          if (!group) return
          pass.setBindGroup(1, group)
        } else if (item.op === Op.drop) return
        else pass.setBindGroup(1, blankGroup)
        pass.draw(4, 1, 0, index)
      })
      pass.end()
      device.queue.submit([encoder.finish()])
    }
    // the browser painted the canvas's elements: copy the changed ones
    canvas.addEventListener('paint', () => {
      const ratio = devicePixelRatio
      for (const text of texts.values()) {
        if (text.current) continue
        const width = text.width * ratio
        const height = text.height * ratio
        const size = [Math.max(Math.ceil(width), 1), Math.max(Math.ceil(height), 1)]
        let target = text.texture
        if (!target || target.width !== size[0] || target.height !== size[1]) {
          target?.destroy()
          target = texture(size)
          text.texture = target
          text.group = imageGroup(target)
        }
        device.queue.copyElementImageToTexture(
          { source: text.element },
          { destination: { texture: target } },
        )
        text.u = width / size[0]!
        text.v = height / size[1]!
        text.current = true
      }
      draw()
    })
    return {
      // the browser sets every text in the first unnamed face, as it sets it in one weight
      async font(data: Uint8Array, family?: string) {
        if (family) return
        const name = `peach-font-${Math.random().toString(36).slice(2)}`
        const face = new FontFace(name, new Uint8Array(data))
        await face.load()
        document.fonts.add(face)
        canvas.style.fontFamily = JSON.stringify(name)
        for (const text of texts.values()) text.current = false
      },
      image(resource: PeachResource, bitmap: ImageBitmap) {
        const { width, height } = bitmap
        const target = texture([width, height])
        device.queue.copyExternalImageToTexture({ source: bitmap }, { texture: target }, [
          width,
          height,
        ])
        bitmap.close()
        if (abi.int('peach_web_resource', core, resource, width, height, 0, 0))
          target.destroy()
        else images.set(resource, [target, imageGroup(target)])
      },
      // draws the surface's last frame
      present(surface: PeachSurface) {
        items = display(surface)
        for (const item of items)
          if (item.op === Op.drop) {
            images.get(item.resource)?.[0].destroy()
            images.delete(item.resource)
          }
        syncTexts()
        draw()
      },
    }
  }
}

export type LightCoreOptions = {
  wasm: BufferSource
  // a `<canvas layoutsubtree>` sized to the surface at `scale`
  canvas: HTMLCanvasElement
  scale: number
}

export async function createLightCore({ wasm, canvas, scale }: LightCoreOptions) {
  canvas.layoutSubtree = true
  const adapter = await navigator.gpu.requestAdapter()
  if (!adapter) throw new Error('WebGPU adapter unavailable')
  const device = await adapter.requestDevice()
  return createWasmCore(wasm, lightPainter(canvas, device, scale))
}
