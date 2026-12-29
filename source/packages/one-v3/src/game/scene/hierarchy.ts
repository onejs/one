import {
  quatConjugate,
  quatMul,
  quatRotateVec,
  type Vec3Tuple,
  type Vec4Tuple,
} from '../math'
import { hasComponentAt, Not, Parent, Schedule, system, type World } from '../world'
import {
  GlobalTransform,
  Hidden,
  InheritedHidden,
  PerspectiveCamera,
  Transform,
} from './components'

const scratchVec = [0, 0, 0]
const scratchQuat = [0, 0, 0, 1]
let visited = new Uint32Array(0)
let hiddenVisited = new Uint32Array(0)
let hiddenAt = new Uint32Array(0)
let visitStamp = 0

type WorldPose = {
  position: [number, number, number]
  rotation: [number, number, number, number]
  scale: [number, number, number]
}

/**
 * propagates local Transform + Parent -> GlobalTransform and Hidden -> InheritedHidden.
 * Roots copy directly; children compose top-down so arbitrary nesting depth works in one pass.
 */
export const propagateHierarchy = system(
  (world) => {
    const dense = world.dense(Transform)
    const checkHidden = world.count(Hidden) > 0 || world.count(InheritedHidden) > 0
    if (!dense.length && !checkHidden) return

    // attach missing poses before taking column views, since add hooks can grow the world.
    const missing = world.dense(Transform, Not(GlobalTransform))
    while (missing.length) world.add(world.idOf(missing[0]), GlobalTransform())

    if (visited.length < world.capacity) {
      visited = new Uint32Array(world.capacity)
      hiddenVisited = new Uint32Array(world.capacity)
      hiddenAt = new Uint32Array(world.capacity)
    }
    visitStamp = (visitStamp + 1) >>> 0
    if (visitStamp === 0) {
      visited.fill(0)
      hiddenVisited.fill(0)
      hiddenAt.fill(0)
      visitStamp = 1
    }
    const stamp = visitStamp

    const { ids, mask } = world.entityColumns()
    const parents = world.count(Parent) ? world.columns(Parent, 'read').entity : undefined
    const parentOf = (slot: number) =>
      parents && hasComponentAt(mask, slot, Parent.id) ? parents[slot] : 0
    const syncHidden = (slot: number, parentId?: number): boolean => {
      if (hiddenVisited[slot] === stamp) return hiddenAt[slot] === stamp
      hiddenVisited[slot] = stamp
      const parent = parentId ?? parentOf(slot)
      const parentHidden =
        parent !== 0 && world.alive(parent) && syncHidden(parent & 0xfffff)
      const hidden = hasComponentAt(mask, slot, Hidden.id) || parentHidden
      if (hidden) hiddenAt[slot] = stamp
      const hadInherited = hasComponentAt(mask, slot, InheritedHidden.id)
      if (hidden && !hadInherited) world.add(ids[slot], InheritedHidden())
      else if (!hidden && hadInherited) world.remove(ids[slot], InheritedHidden)
      return hidden
    }

    if (dense.length) {
      const localCols = world.columns(Transform, 'read')
      const localPos = localCols.position
      const localRot = localCols.rotation
      const localScale = localCols.scale

      const globalCols = world.columns(GlobalTransform, 'read')
      const gPos = globalCols.position
      const gRot = globalCols.rotation
      const gScale = globalCols.scale

      // use one row cursor for writes so only changed fields enter the render snapshot.
      const row = world.row(0, 0)
      const pose = row.get(GlobalTransform)

      const resolve = (slot: number) => {
        visited[slot] = stamp
        const p3 = slot * 3
        const r4 = slot * 4
        const parentId = parentOf(slot)
        let px = localPos[p3]
        let py = localPos[p3 + 1]
        let pz = localPos[p3 + 2]
        let rx = localRot[r4]
        let ry = localRot[r4 + 1]
        let rz = localRot[r4 + 2]
        let rw = localRot[r4 + 3]
        let sx = localScale[p3]
        let sy = localScale[p3 + 1]
        let sz = localScale[p3 + 2]
        if (parentId && world.has(parentId, Transform)) {
          const pSlot = parentId & 0xfffff
          if (visited[pSlot] !== stamp) resolve(pSlot)
          const pp3 = pSlot * 3
          const pr4 = pSlot * 4
          const psx = gScale[pp3],
            psy = gScale[pp3 + 1],
            psz = gScale[pp3 + 2]
          const prx = gRot[pr4],
            pry = gRot[pr4 + 1],
            prz = gRot[pr4 + 2],
            prw = gRot[pr4 + 3]
          quatRotateVec(prx, pry, prz, prw, px * psx, py * psy, pz * psz, scratchVec)
          px = Math.fround(gPos[pp3] + scratchVec[0])
          py = Math.fround(gPos[pp3 + 1] + scratchVec[1])
          pz = Math.fround(gPos[pp3 + 2] + scratchVec[2])
          quatMul(prx, pry, prz, prw, rx, ry, rz, rw, scratchQuat)
          rx = Math.fround(scratchQuat[0])
          ry = Math.fround(scratchQuat[1])
          rz = Math.fround(scratchQuat[2])
          rw = Math.fround(scratchQuat[3])
          sx = Math.fround(psx * sx)
          sy = Math.fround(psy * sy)
          sz = Math.fround(psz * sz)
        }

        row.index = slot
        row.id = ids[slot]
        if (gPos[p3] !== px || gPos[p3 + 1] !== py || gPos[p3 + 2] !== pz)
          pose.position.set(px, py, pz)
        if (
          gRot[r4] !== rx ||
          gRot[r4 + 1] !== ry ||
          gRot[r4 + 2] !== rz ||
          gRot[r4 + 3] !== rw
        )
          pose.rotation.set(rx, ry, rz, rw)
        if (gScale[p3] !== sx || gScale[p3 + 1] !== sy || gScale[p3 + 2] !== sz)
          pose.scale.set(sx, sy, sz)

        if (checkHidden) syncHidden(slot, parentId)
      }

      for (let i = 0; i < dense.length; i++) {
        const slot = dense[i]
        if (visited[slot] !== stamp) resolve(slot)
      }
    }

    if (checkHidden) {
      const parented = world.dense(Parent, Not(Transform))
      for (let i = 0; i < parented.length; i++) {
        const slot = parented[i]
        syncHidden(slot)
      }
      const lingering = world.dense(InheritedHidden, Not(Transform))
      for (let i = 0; i < lingering.length; i++) {
        const slot = lingering[i]
        syncHidden(slot)
      }
    }
  },
  { schedule: Schedule.PostUpdate },
)

/** computes an entity's world pose immediately (even if a parent moved mid-tick before PostUpdate) */
export function globalTransform(world: World, id: number): WorldPose {
  if (!world.has(id, Transform))
    return { position: [0, 0, 0], rotation: [0, 0, 0, 1], scale: [1, 1, 1] }
  const chain: number[] = []
  let cur = id
  while (cur && world.has(cur, Transform)) {
    chain.push(cur)
    cur = world.parent(cur)
  }
  const cols = world.columns(Transform, 'read')
  let px = 0,
    py = 0,
    pz = 0
  let rx = 0,
    ry = 0,
    rz = 0,
    rw = 1
  let sx = 1,
    sy = 1,
    sz = 1
  for (let i = chain.length - 1; i >= 0; i--) {
    const slot = chain[i] & 0xfffff
    const p3 = slot * 3
    const r4 = slot * 4
    quatRotateVec(
      rx,
      ry,
      rz,
      rw,
      cols.position[p3] * sx,
      cols.position[p3 + 1] * sy,
      cols.position[p3 + 2] * sz,
      scratchVec,
    )
    px += scratchVec[0]
    py += scratchVec[1]
    pz += scratchVec[2]
    quatMul(
      rx,
      ry,
      rz,
      rw,
      cols.rotation[r4],
      cols.rotation[r4 + 1],
      cols.rotation[r4 + 2],
      cols.rotation[r4 + 3],
      scratchQuat,
    )
    rx = scratchQuat[0]
    ry = scratchQuat[1]
    rz = scratchQuat[2]
    rw = scratchQuat[3]
    sx *= cols.scale[p3]
    sy *= cols.scale[p3 + 1]
    sz *= cols.scale[p3 + 2]
  }
  return {
    position: [px, py, pz],
    rotation: [rx, ry, rz, rw],
    scale: [sx, sy, sz],
  }
}

/**
 * positions `dst` camera relative to `exit` the same way `src` camera is relative to `entry`,
 * and sets `dst`'s oblique clipPlane to the exit plane (for portals and mirrors).
 */
export function relativeTo(
  world: World,
  dst: number,
  src: number,
  entry: number,
  exit: number,
) {
  const s = globalTransform(world, src)
  const en = globalTransform(world, entry)
  const ex = globalTransform(world, exit)
  const invEn = quatConjugate(en.rotation)
  // local offset in entry space
  const dPos: Vec3Tuple = [
    s.position[0] - en.position[0],
    s.position[1] - en.position[1],
    s.position[2] - en.position[2],
  ]
  const localPos = [0, 0, 0]
  quatRotateVec(
    invEn[0],
    invEn[1],
    invEn[2],
    invEn[3],
    dPos[0],
    dPos[1],
    dPos[2],
    localPos,
  )
  const worldPos = [0, 0, 0]
  quatRotateVec(
    ex.rotation[0],
    ex.rotation[1],
    ex.rotation[2],
    ex.rotation[3],
    localPos[0],
    localPos[1],
    localPos[2],
    worldPos,
  )
  const localRot = [0, 0, 0, 1]
  quatMul(
    invEn[0],
    invEn[1],
    invEn[2],
    invEn[3],
    s.rotation[0],
    s.rotation[1],
    s.rotation[2],
    s.rotation[3],
    localRot,
  )
  const outRot: [number, number, number, number] = [0, 0, 0, 1]
  quatMul(
    ex.rotation[0],
    ex.rotation[1],
    ex.rotation[2],
    ex.rotation[3],
    localRot[0],
    localRot[1],
    localRot[2],
    localRot[3],
    outRot,
  )
  const t = world.entity(dst).get(Transform)
  t.position.set(
    ex.position[0] + worldPos[0],
    ex.position[1] + worldPos[1],
    ex.position[2] + worldPos[2],
  )
  t.rotation.set(outRot[0], outRot[1], outRot[2], outRot[3])

  // compute exit plane normal (+z of exit) in dst camera view space for oblique clipping
  if (world.has(dst, PerspectiveCamera)) {
    const exitNormal = [0, 0, 0]
    quatRotateVec(
      ex.rotation[0],
      ex.rotation[1],
      ex.rotation[2],
      ex.rotation[3],
      0,
      0,
      1,
      exitNormal,
    )
    const invDst: Vec4Tuple = quatConjugate(outRot)
    const vn = [0, 0, 0]
    quatRotateVec(
      invDst[0],
      invDst[1],
      invDst[2],
      invDst[3],
      exitNormal[0],
      exitNormal[1],
      exitNormal[2],
      vn,
    )
    const relExit = [
      ex.position[0] - (ex.position[0] + worldPos[0]),
      ex.position[1] - (ex.position[1] + worldPos[1]),
      ex.position[2] - (ex.position[2] + worldPos[2]),
    ]
    const vp = [0, 0, 0]
    quatRotateVec(
      invDst[0],
      invDst[1],
      invDst[2],
      invDst[3],
      relExit[0],
      relExit[1],
      relExit[2],
      vp,
    )
    // view space: x = -localX, y = +localY, z = -localZ
    const nx = -vn[0],
      ny = vn[1],
      nz = -vn[2]
    const px = -vp[0],
      py = vp[1],
      pz = -vp[2]
    const dist = -(nx * px + ny * py + nz * pz)
    world.entity(dst).get(PerspectiveCamera).clipPlane.set(nx, ny, nz, dist)
  }
}

export { Parent }
