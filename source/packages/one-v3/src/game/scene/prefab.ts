import { AssetStore, hold, release, type AssetOptions } from '../assets'
import { assetField, component, Name, Not, tag, type Bundle, type World } from '../world'
import { Model, Transform } from './components'
import { nodeTransform, open } from './glb'
import { sceneHooks } from './input'
import type { Vec3Tuple, Vec4Tuple } from '../math'
import type { glbSkins } from './glbAnimation'

type PrefabNode = {
  readonly name: string | undefined
  readonly parent: number
  readonly position: Vec3Tuple
  readonly rotation: Vec4Tuple
  readonly scale: Vec3Tuple
  readonly rig?: { skeleton: number; skin: Bundle }
  readonly parts: readonly {
    mesh: number
    material: number
    position: Vec3Tuple
  }[]
}

const prefabs = /* @__PURE__ */ new AssetStore<readonly PrefabNode[]>(
  'prefab',
  (nodes) => nodes.length * 64,
  true,
)

type Opened = ReturnType<typeof open>
type ReadSkin = ReturnType<typeof glbSkins>
function parse({ gltf, part, roots }: Opened, readSkin?: ReadSkin) {
  const nodes: PrefabNode[] = []
  const skins = new Map<number, ReturnType<ReadSkin>>()
  const visit = (index: number, parent: number) => {
    const node = gltf.nodes[index]
    const at = nodes.length
    let skin: ReturnType<ReadSkin> | undefined
    if (readSkin && node.mesh !== undefined && node.skin !== undefined) {
      skin = skins.get(node.skin)
      if (!skin) {
        skin = readSkin(node.skin)
        skins.set(node.skin, skin)
      }
    }
    nodes.push({
      name: node.name,
      parent,
      ...nodeTransform(node),
      rig: skin && { skeleton: skin.id, skin: skin.bundle },
      parts:
        node.mesh === undefined
          ? []
          : gltf.meshes[node.mesh].primitives.map((primitive) => {
              const { mesh, material, position } = part(
                primitive,
                identity,
                [],
                skin?.vertices(primitive.attributes),
              )
              return { mesh, material, position }
            }),
    })
    for (const child of node.children ?? []) visit(child, at)
  }
  try {
    for (const root of roots) visit(root, -1)
    return nodes
  } catch (error) {
    for (const skin of skins.values()) release(skin.id)
    throw error
  }
}

const identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]

/** a glTF scene hierarchy asset, spawned as child entities by Scene.Instance */
export function prefab(
  source: ArrayBuffer | (() => Promise<ArrayBuffer>),
  options: AssetOptions & { attribute?: string } = {},
): number {
  sceneHooks.first.add(spawnInstances)
  const prepare = (data: ArrayBuffer) => {
    const opened = open(data, options)
    if (!opened.gltf.skins?.length) return parse(opened)
    return async () => {
      const { glbSkins } = await import('./glbAnimation')
      return parse(opened, glbSkins(opened, options.pool))
    }
  }
  const data =
    typeof source === 'function'
      ? async () => {
          const prepared = prepare(await source())
          return typeof prepared === 'function' ? prepared() : prepared
        }
      : prepare(source)
  const id = prefabs.register(data, {
    ...options,
    forEachDependency(visit) {
      const nodes = prefabs.get(id)
      if (!nodes) return
      for (const { parts, rig } of nodes) {
        for (const part of parts) {
          visit(part.mesh)
          visit(part.material)
        }
        if (rig) visit(rig.skeleton)
      }
    },
    onDrop: (nodes) => {
      const rigs = new Set(nodes.flatMap((node) => (node.rig ? [node.rig.skeleton] : [])))
      for (const skeleton of rigs) release(skeleton)
    },
  })
  if (typeof source !== 'function' && typeof data === 'function') hold(id)
  return id
}

/** instantiates a prefab's hierarchy as children of this entity once the prefab has loaded */
export const Instance = /* @__PURE__ */ component({ prefab: assetField })
const Spawned = /* @__PURE__ */ tag('PrefabSpawned')

function spawnInstances(world: World) {
  for (const owner of Array.from(world.query(Instance, Not(Spawned)), (row) => row.id)) {
    const nodes = prefabs.resolve(world.entity(owner).get(Instance).prefab)?.value
    if (!nodes) continue
    const ids: number[] = []
    for (const node of nodes) {
      const entity = world.spawn(
        Transform({
          position: node.position,
          rotation: node.rotation,
          scale: node.scale,
        }),
        ...(node.name ? [Name(node.name)] : []),
      )
      world.reparent(entity, node.parent < 0 ? owner : ids[node.parent])
      ids.push(entity)
      for (const p of node.parts)
        world.reparent(
          world.spawn(
            Transform({ position: p.position }),
            Model({ mesh: p.mesh, material: p.material }),
            node.rig?.skin,
          ),
          node.rig ? owner : entity,
        )
    }
    world.add(owner, Spawned())
  }
}
