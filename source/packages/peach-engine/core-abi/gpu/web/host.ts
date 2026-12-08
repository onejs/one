import { readHandle } from '@one/runtime/core/web/handle'
import {
  PeachError,
  PeachStatus,
  statusOf,
  type PeachCore,
  type PeachNode,
  type PeachSurface,
} from '@one/runtime/web/coreContract'
import {
  closurePainter,
  type FetchImageBlob,
  type WasmAbi,
} from '@one/runtime/web/wasm-core'
import { packCssColor } from '../../../../one-runtime/src/web/pack-ops'
import { createWasmCore } from '../../../../one-runtime/src/web/standalone-wasm-link'
import type {
  DirectWebGpuClasses,
  WebGpuEnums,
  prepareDirectWebGpu,
} from '@one/runtime/globals/browser-webgpu/direct-webgpu'

export interface DirectWebGpuGlue {
  readonly enums: WebGpuEnums
  prepare(classes?: DirectWebGpuClasses): ReturnType<typeof prepareDirectWebGpu>
}

function ok(result: number): number {
  if (result < 0) throw new PeachError(statusOf(-result), `gpu ${-result}`)
  return result
}

function check(st: number): void {
  if (st !== PeachStatus.ok) throw new PeachError(statusOf(st), `gpu ${st}`)
}

export interface WorkletImports {
  peach_worklet_call?: (target: number, name: number, packet: number) => number
  peach_worklet_get?: (target: number, key: number, index: number) => number
}

// tier 3 browser GPU core over direct_webgpu.cpp: composes via peach_webgpu_canvas_texture,
// feeds layer transactions straight into browser_tree.cpp, and drains input into PointerArena.
export async function createGpuCore(
  wasm: BufferSource | WebAssembly.Module,
  gpuGlue: DirectWebGpuGlue,
  fetchImageBlob?: FetchImageBlob,
  configureModule?: (
    exports: WebAssembly.Exports,
    worklets: WorkletImports,
  ) => (core: PeachCore) => void,
) {
  const binding = gpuGlue.prepare()
  const worklets: WorkletImports = {}
  let exports!: WebAssembly.Exports
  let configureCore: ((core: PeachCore) => void) | undefined

  const core = await createWasmCore(
    wasm,
    (abi) => {
      binding.initialize(exports)
      const fn = (name: string) => {
        const f = exports[name]
        if (typeof f !== 'function') throw new Error(name)
        return f
      }
      const attachFn = fn('peach_web_gpu_attach')
      const importFn = fn('peach_webgpu_import')
      const releaseFn = fn('peach_webgpu_release')
      const acquireFn = fn('peach_web_gpu_layer_acquire')
      const treeCreateFn = fn('peach_web_gpu_tree_create')
      const { font, image } = closurePainter(abi)
      const u32 = (o = 0) => abi.view().getUint32(abi.scratch + o, true)
      return {
        font,
        image,
        normalizeBarColor: (value: string) => packCssColor(abi, value),
        openExtension: <T>(open: (abi: WasmAbi) => T) => open(abi),
        attach(
          surface: PeachSurface,
          device: GPUDevice,
          format: 'rgba8unorm' | 'bgra8unorm',
        ) {
          check(Number(attachFn(abi.core, surface, device, +(format === 'bgra8unorm'))))
        },
        bindCanvas(context: GPUCanvasContext): number {
          const h = Number(importFn(context))
          if (!h) throw new Error('canvas')
          return h
        },
        releaseCanvas(canvas: number): void {
          if (canvas) releaseFn(canvas)
        },
        compose(surface: PeachSurface, canvas: number, timeMs: number): boolean {
          return (
            ok(
              abi.int('peach_web_gpu_compose_canvas', abi.core, surface, canvas, timeMs),
            ) !== 0
          )
        },
        composeDue(surface: PeachSurface): boolean {
          abi.ok('peach_gpu_compose_due', abi.core, surface, abi.scratch)
          return u32() !== 0
        },
        createBrowserTree(
          device: GPUDevice,
          format: 'rgba8unorm' | 'bgra8unorm',
        ): number {
          const t = Number(treeCreateFn(device, +(format === 'bgra8unorm')))
          if (!t) throw new Error('tree')
          return t
        },
        releaseBrowserTree(tree: number): void {
          if (tree) abi.call('peach_web_gpu_tree_release', tree)
        },
        commitBrowserTree(surface: PeachSurface, tree: number, full = false): boolean {
          return (
            ok(
              abi.int(
                'peach_web_gpu_commit_browser_tree',
                abi.core,
                surface,
                tree,
                +full,
              ),
            ) !== 0
          )
        },
        composeBrowserTree(
          tree: number,
          canvas: number,
          timeMs: number,
          subtree = 0,
        ): number {
          return abi.int(
            'peach_web_gpu_tree_compose_canvas',
            tree,
            canvas,
            timeMs,
            subtree,
          )
        },
        frameAndCompose(
          surface: PeachSurface,
          canvas: number,
          timeMs: number,
          tree = 0,
          full = false,
        ): number {
          return ok(
            abi.int(
              'peach_web_gpu_frame_compose',
              abi.core,
              surface,
              canvas,
              timeMs,
              tree,
              +full,
            ),
          )
        },
        drainInput(surface: PeachSurface, records: Float64Array): number {
          return records.length
            ? ok(
                abi.withBytes(
                  new Uint8Array(records.buffer, records.byteOffset, records.byteLength),
                  (p) =>
                    abi.int(
                      'peach_web_gpu_drain_input',
                      abi.core,
                      surface,
                      p,
                      records.length,
                    ),
                ),
              )
            : 0
        },
        content(
          surface: PeachSurface,
          id: number,
          node: PeachNode = 0,
          inlineOnly = false,
        ) {
          abi.ok('peach_gpu_content', abi.core, surface, id, BigInt(node), +inlineOnly)
        },
        contentCommit(surface: PeachSurface, operations: readonly number[]) {
          const v = new Float64Array(operations)
          abi.withBytes(new Uint8Array(v.buffer), (p) =>
            abi.ok('peach_gpu_content_commit', abi.core, surface, p, v.length),
          )
        },
        contentParent(node: PeachNode) {
          abi.ok('peach_gpu_content_parent', abi.core, BigInt(node), abi.scratch)
          return u32()
        },
        virtualView(node: PeachNode) {
          const st = abi.int(
            'peach_mount_virtual_view',
            abi.core,
            BigInt(node),
            abi.scratch,
          )
          if (st === PeachStatus.staleHandle) return null
          check(st)
          const v = abi.view()
          const raw = u32()
          const mode: 0 | 1 | 2 | undefined =
            raw === 0 || raw === 1 || raw === 2 ? raw : undefined
          if (mode === undefined) throw new Error('mode')
          const rect = (o: number) => ({
            x: v.getFloat64(abi.scratch + o, true),
            y: v.getFloat64(abi.scratch + o + 8, true),
            width: v.getFloat64(abi.scratch + o + 16, true),
            height: v.getFloat64(abi.scratch + o + 24, true),
          })
          return { mode, targetRect: rect(8), thresholdRect: rect(40) }
        },
        mountPath(node: PeachNode, content = 0, previous?: number[]) {
          abi.ok(
            'peach_gpu_mount_path',
            abi.core,
            BigInt(node),
            content,
            abi.scratch,
            abi.scratch + 4,
          )
          const values = new Float64Array(abi.view().buffer, u32(), u32(4))
          return previous?.length === values.length &&
            values.every((x, i) => previous[i] === x)
            ? previous
            : Array.from(values)
        },
        mountRevision(surface: PeachSurface) {
          abi.ok('peach_gpu_mount_revision', abi.core, surface, abi.scratch)
          return u32()
        },
        mountOrder(
          surface: PeachSurface,
          content: number,
          visualNodes: readonly PeachNode[],
          interactionNodes: readonly PeachNode[] = [],
        ) {
          const nodes = BigUint64Array.from([...visualNodes, ...interactionNodes], BigInt)
          abi.withBytes(new Uint8Array(nodes.buffer), (p) =>
            abi.ok(
              'peach_gpu_mount_order',
              abi.core,
              surface,
              content,
              p,
              nodes.length,
              visualNodes.length,
              abi.scratch,
              abi.scratch + 4,
              abi.scratch + 8,
            ),
          )
          const v = abi.view()
          const ptr = u32()
          return {
            entries: Array.from({ length: u32(4) / 2 }, (_, i) => {
              const at = ptr + i * 16
              const k = v.getUint32(at + 8, true)
              return {
                node: readHandle(v, at),
                foreground: k === 1,
                orderedBacking: k === 2,
              }
            }),
            needsBacking: u32(8) !== 0,
          }
        },
        contentCompose(surface: PeachSurface, id: number, canvas: number): boolean {
          return (
            ok(
              abi.int(
                'peach_web_gpu_content_compose_canvas',
                abi.core,
                surface,
                id,
                canvas,
              ),
            ) !== 0
          )
        },
        contentGeneration(surface: PeachSurface, id: number) {
          abi.ok('peach_gpu_content_generation', abi.core, surface, id, abi.scratch)
          return abi.view().getBigUint64(abi.scratch, true)
        },
        acquire(node: PeachNode, opaque = false): GPUTexture {
          const texture = acquireFn(abi.core, BigInt(node), +opaque, abi.scratch)
          check(u32())
          if (!(texture instanceof GPUTexture))
            throw new PeachError(PeachStatus.host, 'texture')
          return texture
        },
        present(node: PeachNode) {
          abi.ok('peach_gpu_layer_present', abi.core, BigInt(node))
        },
      }
    },
    async (compiled, imports) => {
      const env: Record<string, WebAssembly.ImportValue> = {
        ...imports.env,
        peach_worklet_call: (t: number, n: number, p: number) =>
          worklets.peach_worklet_call?.(t, n, p) ?? 0,
        peach_worklet_get: (t: number, k: number, i: number) =>
          worklets.peach_worklet_get?.(t, k, i) ?? 0,
      }
      for (const [k, v] of Object.entries(binding.imports.peachWebGpu))
        env['peach_gpu_' + k] = v
      const instance = await WebAssembly.instantiate(compiled, { ...imports, env })
      exports = instance.exports
      configureCore = configureModule?.(exports, worklets)
      return instance
    },
    fetchImageBlob,
  )
  configureCore?.(core)
  return core
}
