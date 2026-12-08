export const columnWidths = [1, 8, 1, 1, 1, 3, 1, 1, 1, 1, 3, 4, 3, 3, 1, 1] as const

export interface PhysicsDriver {
  (
    op: 0,
    extent: number,
    dt: number,
    epoch: number,
    ...columns: ArrayBufferView[]
  ): number
  (op: 1, ray: Float32Array): ArrayBuffer | undefined
  (op: 2): ArrayBuffer
}

export type CreatePhysics = (
  gravity: Float32Array,
  components: Uint32Array,
) => PhysicsDriver | Promise<PhysicsDriver>
