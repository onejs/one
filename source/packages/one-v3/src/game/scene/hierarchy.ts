import {
  quatConjugate,
  quatMul,
  quatRotateVec,
  type Vec3Tuple,
  type Vec4Tuple,
} from '../math'
import {
  hasComponentAt,
  markDirtySlot,
  Not,
  Parent,
  Schedule,
  system,
  type DataStore,
  type World,
} from '../world'
import {
  GlobalTransform,
  Hidden,
  InheritedHidden,
  PerspectiveCamera,
  Transform,
} from './components'

const scratchVec = [0, 0, 0]
const scratchQuat = [0, 0, 0, 1]

type HierarchyState = {
  initialized: boolean
  visited: Uint32Array
  queued: Uint32Array
  hiddenVisited: Uint32Array
  hiddenAt: Uint32Array
  work: number[]
  stamp: number
  transformSeq: number
  parentSeq: number
  globalSeq: number
  hiddenSeq: number
  inheritedHiddenSeq: number
}

const hierarchyStates = new WeakMap<World, HierarchyState>()

function stateOf(world: World): HierarchyState {
  let state = hierarchyStates.get(world)
  if (!state) {
    state = {
      initialized: false,
      visited: new Uint32Array(0),
      queued: new Uint32Array(0),
      hiddenVisited: new Uint32Array(0),
      hiddenAt: new Uint32Array(0),
      work: [],
      stamp: 0,
      transformSeq: -1,
      parentSeq: -1,
      globalSeq: -1,
      hiddenSeq: -1,
      inheritedHiddenSeq: -1,
    }
    hierarchyStates.set(world, state)
  }
  return state
}

function clearDirty(store: DataStore) {
  store.dirtyOverflow = false
  if (!store.dirtySlots) return
  store.dirtySlots.length = 0
  store.dirtyGen = (store.dirtyGen + 1) >>> 0
  if (store.dirtyGen === 0) {
    store.dirtyEpoch!.fill(0)
    store.dirtyGen = 1
  }
}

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

    const state = stateOf(world)
    const tStore = dense.length ? world.trackDirty(Transform) : undefined
    const pStore = world.trackDirty(Parent)
    const gStore = dense.length ? world.trackDirty(GlobalTransform) : undefined
    const hStore = world.storeState(Hidden)
    const ihStore = world.storeState(InheritedHidden)

    const tSeq = tStore?.changeSeq ?? 0
    const pSeq = pStore.changeSeq
    const gSeq = gStore?.changeSeq ?? 0
    const hSeq = hStore?.changeSeq ?? 0
    const ihSeq = ihStore?.changeSeq ?? 0

    const tExposed = tStore?.columnExposed ?? false
    const pExposed = pStore.columnExposed
    const gExposed = gStore?.columnExposed ?? false
    const fullScan = !state.initialized || tExposed || pExposed || gExposed

    const transformsDirty =
      dense.length > 0 &&
      (fullScan ||
        tSeq !== state.transformSeq ||
        pSeq !== state.parentSeq ||
        gSeq !== state.globalSeq)
    const hiddenDirty =
      checkHidden &&
      (pExposed ||
        hSeq !== state.hiddenSeq ||
        pSeq !== state.parentSeq ||
        ihSeq !== state.inheritedHiddenSeq)

    if (!transformsDirty && !hiddenDirty) return

    if (state.visited.length < world.capacity) {
      state.visited = new Uint32Array(world.capacity)
      state.queued = new Uint32Array(world.capacity)
      state.hiddenVisited = new Uint32Array(world.capacity)
      state.hiddenAt = new Uint32Array(world.capacity)
    }
    state.stamp = (state.stamp + 1) >>> 0
    if (state.stamp === 0) {
      state.visited.fill(0)
      state.queued.fill(0)
      state.hiddenVisited.fill(0)
      state.hiddenAt.fill(0)
      state.stamp = 1
    }
    const stamp = state.stamp
    const { visited, queued, hiddenVisited, hiddenAt } = state

    const { ids, mask } = world.entityColumns()
    const parents = world.count(Parent) ? pStore.columns.entity : undefined
    const parentIdComp = Parent.id

    if (transformsDirty && tStore && gStore) {
      const localPos = tStore.columns.position
      const localRot = tStore.columns.rotation
      const localScale = tStore.columns.scale

      const gPos = gStore.columns.position
      const gRot = gStore.columns.rotation
      const gScale = gStore.columns.scale
      const gPosShared = gStore.shared?.position
      const gRotShared = gStore.shared?.rotation
      const gScaleShared = gStore.shared?.scale
      const gChangedTick = gStore.changedTick
      const changeEpoch = world.changeEpoch
      const dying = world.dying
      const transformId = Transform.id
      let anyGlobalChanged = false

      const writePose = (
        slot: number,
        p3: number,
        r4: number,
        px: number,
        py: number,
        pz: number,
        rx: number,
        ry: number,
        rz: number,
        rw: number,
        sx: number,
        sy: number,
        sz: number,
      ) => {
        const opx = gPos[p3],
          opy = gPos[p3 + 1],
          opz = gPos[p3 + 2]
        gPos[p3] = px
        gPos[p3 + 1] = py
        gPos[p3 + 2] = pz
        let changed = gPos[p3] !== opx || gPos[p3 + 1] !== opy || gPos[p3 + 2] !== opz
        if (changed && gPosShared) gPosShared.mark(slot)

        const orx = gRot[r4],
          ory = gRot[r4 + 1],
          orz = gRot[r4 + 2],
          orw = gRot[r4 + 3]
        gRot[r4] = rx
        gRot[r4 + 1] = ry
        gRot[r4 + 2] = rz
        gRot[r4 + 3] = rw
        if (
          gRot[r4] !== orx ||
          gRot[r4 + 1] !== ory ||
          gRot[r4 + 2] !== orz ||
          gRot[r4 + 3] !== orw
        ) {
          if (gRotShared) gRotShared.mark(slot)
          changed = true
        }

        const osx = gScale[p3],
          osy = gScale[p3 + 1],
          osz = gScale[p3 + 2]
        gScale[p3] = sx
        gScale[p3 + 1] = sy
        gScale[p3 + 2] = sz
        if (gScale[p3] !== osx || gScale[p3 + 1] !== osy || gScale[p3 + 2] !== osz) {
          if (gScaleShared) gScaleShared.mark(slot)
          changed = true
        }

        if (changed) {
          gChangedTick[slot] = changeEpoch
          gStore.changeSeq++
          markDirtySlot(gStore, slot)
          anyGlobalChanged = true
        }
      }

      const composeSlot = (slot: number, pSlot: number) => {
        const p3 = slot * 3
        const r4 = slot * 4
        const pp3 = pSlot * 3
        const pr4 = pSlot * 4
        const psx = gScale[pp3],
          psy = gScale[pp3 + 1],
          psz = gScale[pp3 + 2]
        const prx = gRot[pr4],
          pry = gRot[pr4 + 1],
          prz = gRot[pr4 + 2],
          prw = gRot[pr4 + 3]
        quatRotateVec(
          prx,
          pry,
          prz,
          prw,
          localPos[p3] * psx,
          localPos[p3 + 1] * psy,
          localPos[p3 + 2] * psz,
          scratchVec,
        )
        quatMul(
          prx,
          pry,
          prz,
          prw,
          localRot[r4],
          localRot[r4 + 1],
          localRot[r4 + 2],
          localRot[r4 + 3],
          scratchQuat,
        )
        writePose(
          slot,
          p3,
          r4,
          gPos[pp3] + scratchVec[0],
          gPos[pp3 + 1] + scratchVec[1],
          gPos[pp3 + 2] + scratchVec[2],
          scratchQuat[0],
          scratchQuat[1],
          scratchQuat[2],
          scratchQuat[3],
          psx * localScale[p3],
          psy * localScale[p3 + 1],
          psz * localScale[p3 + 2],
        )
      }

      const copyRoot = (slot: number) => {
        const p3 = slot * 3
        const r4 = slot * 4
        writePose(
          slot,
          p3,
          r4,
          localPos[p3],
          localPos[p3 + 1],
          localPos[p3 + 2],
          localRot[r4],
          localRot[r4 + 1],
          localRot[r4 + 2],
          localRot[r4 + 3],
          localScale[p3],
          localScale[p3 + 1],
          localScale[p3 + 2],
        )
      }

      const tDirty = tStore.dirtySlots!
      const pDirty = pStore.dirtySlots!
      const gDirty = gStore.dirtySlots!
      const useFull =
        fullScan ||
        tStore.dirtyOverflow ||
        pStore.dirtyOverflow ||
        gStore.dirtyOverflow ||
        tDirty.length + pDirty.length + gDirty.length > dense.length >> 1

      if (useFull) {
        const resolveAll = (slot: number) => {
          visited[slot] = stamp
          const parentId =
            parents && hasComponentAt(mask, slot, parentIdComp) ? parents[slot] : 0
          const pSlot = parentId & 0xfffff
          if (
            parentId !== 0 &&
            ids[pSlot] === parentId &&
            !dying[pSlot] &&
            hasComponentAt(mask, pSlot, transformId)
          ) {
            if (visited[pSlot] !== stamp) resolveAll(pSlot)
            composeSlot(slot, pSlot)
          } else {
            copyRoot(slot)
          }
        }
        for (let i = 0; i < dense.length; i++) {
          const slot = dense[i]
          if (visited[slot] !== stamp) resolveAll(slot)
        }
      } else {
        const work = state.work
        work.length = 0
        const enqueue = (slot: number) => {
          if (queued[slot] === stamp) return
          queued[slot] = stamp
          if (!dying[slot] && hasComponentAt(mask, slot, transformId)) work.push(slot)
          const id = ids[slot]
          if (id === 0) return
          const kids = world.children(id)
          for (let i = 0; i < kids.length; i++) {
            const kidSlot = kids[i]! & 0xfffff
            if (queued[kidSlot] !== stamp) enqueue(kidSlot)
          }
        }
        for (let i = 0; i < tDirty.length; i++) enqueue(tDirty[i]!)
        for (let i = 0; i < pDirty.length; i++) enqueue(pDirty[i]!)
        for (let i = 0; i < gDirty.length; i++) enqueue(gDirty[i]!)

        const resolveQueued = (slot: number) => {
          visited[slot] = stamp
          const parentId =
            parents && hasComponentAt(mask, slot, parentIdComp) ? parents[slot] : 0
          const pSlot = parentId & 0xfffff
          if (
            parentId !== 0 &&
            ids[pSlot] === parentId &&
            !dying[pSlot] &&
            hasComponentAt(mask, pSlot, transformId)
          ) {
            if (queued[pSlot] === stamp && visited[pSlot] !== stamp) resolveQueued(pSlot)
            composeSlot(slot, pSlot)
          } else {
            copyRoot(slot)
          }
        }
        for (let i = 0; i < work.length; i++) {
          const slot = work[i]!
          if (visited[slot] !== stamp) resolveQueued(slot)
        }
      }

      if (anyGlobalChanged) world.requestRender()
      clearDirty(tStore)
      clearDirty(pStore)
      clearDirty(gStore)
      state.initialized = true
      state.transformSeq = tStore.changeSeq
      state.parentSeq = pStore.changeSeq
      state.globalSeq = gStore.changeSeq
    }

    if (hiddenDirty) {
      const hiddenId = Hidden.id
      const inheritedId = InheritedHidden.id
      const syncHidden = (slot: number): boolean => {
        if (hiddenVisited[slot] === stamp) return hiddenAt[slot] === stamp
        hiddenVisited[slot] = stamp
        const parent =
          parents && hasComponentAt(mask, slot, parentIdComp) ? parents[slot] : 0
        const parentHidden =
          parent !== 0 && world.alive(parent) && syncHidden(parent & 0xfffff)
        const hidden = hasComponentAt(mask, slot, hiddenId) || parentHidden
        if (hidden) hiddenAt[slot] = stamp
        const hadInherited = hasComponentAt(mask, slot, inheritedId)
        if (hidden && !hadInherited) world.add(ids[slot], InheritedHidden())
        else if (!hidden && hadInherited) world.remove(ids[slot], InheritedHidden)
        return hidden
      }

      const hiddenList = world.dense(Hidden)
      for (let i = 0; i < hiddenList.length; i++) syncHidden(hiddenList[i])
      const parentList = world.dense(Parent)
      for (let i = 0; i < parentList.length; i++) syncHidden(parentList[i])
      // reverse walk tolerates immediate swap-remove when propagateHierarchy runs outside a tick.
      const inheritedList = world.dense(InheritedHidden)
      for (let i = inheritedList.length - 1; i >= 0; i--) {
        if (i < inheritedList.length) syncHidden(inheritedList[i])
      }

      state.hiddenSeq = world.storeState(Hidden)?.changeSeq ?? 0
      state.parentSeq = pStore.changeSeq
      state.inheritedHiddenSeq = world.storeState(InheritedHidden)?.changeSeq ?? 0
    } else if (!checkHidden) {
      state.hiddenSeq = hSeq
      state.inheritedHiddenSeq = ihSeq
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
