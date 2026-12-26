---
title: "3D and games"
description: "ECS-first 3D game engine with typed numeric columns, plugins, schedules, entity hierarchy, unified asset pools, native-below-the-app WebGPU rendering, and TypeGPU shaders."
---

`one/game` is One's ECS-first 3D game engine. Everything in a game — entities, transforms, hierarchy, cameras, lights, shadows, look volumes, post effects, audio sources, animations, and physics bodies — is stored in typed numeric columns (`World`). On native platforms the frame path runs in C++ against Dawn/WebGPU directly from shared memory with zero framework JavaScript per frame; on the web the same C++ Frame Core runs lazily as a small standalone Wasm module against browser WebGPU. HTML, CSS, and `one/ui` draw on top as the HUD.

Install the optional `typegpu` peer dependency (`bun add typegpu`) in projects that import `one/game`. Set `typegpu: true` in `one.config.ts` when authoring custom TypeGPU shader functions.

<DocExample name="tidekeep-embed" />

## World ECS

`World.create()` creates a lightweight ECS world that runs identically in the browser, in a native app, and headless in a Bun test (`world.run(seconds)`). Attach engine capabilities with `world.use(...)`.

### Components and field kinds

Every data component stores its fields in contiguous typed columns so native code reads them directly and values cross `'use background'` workers cleanly.

```ts
import { GPU, World } from 'one/game'

// Numeric & vector fields: GPU.f32, GPU.i32, GPU.u32, GPU.vec2f, GPU.vec3f, GPU.vec4f
export const Velocity = World.component({ linear: GPU.vec3f, drag: GPU.f32 }, { drag: 0.1 })

// Extended u32-backed field kinds
export const State = World.component({
  mode: World.enum('idle', 'patrol', 'chase'), // cursor reads/writes string union
  grounded: World.bool,                        // cursor reads/writes boolean
  target: World.entity,                        // generational entity id (0 = none)
  mesh: World.asset,                           // generational asset id; auto use-counted
})

export const Enemy = World.tag('Enemy')
export const Label = World.js<string>('Label') // JS-only component; never reaches GPU/native
```

### Plugins, schedules, system sets, and states

Compose systems into plugins and place them on built-in schedules (`Startup`, `First`, `PreUpdate`, `FixedUpdate`, `Update`, `PostUpdate`, `Last`). Topological ordering runs once at registration and rejects cycles immediately.

```ts
const Mode = World.state<'menu' | 'edit' | 'race'>('menu')
const PhysicsSet = World.set('physics')
const GameplaySet = World.set('gameplay')

const moveSystem = World.system(
  (world, dt) => {
    for (const row of world.query(Scene.Transform, Velocity)) {
      const t = row.get(Scene.Transform)
      const v = row.get(Velocity)
      t.position.x += v.linear.x * dt
      t.position.y += v.linear.y * dt
      t.position.z += v.linear.z * dt
    }
  },
  {
    schedule: World.Schedule.FixedUpdate,
    inSet: GameplaySet,
    after: PhysicsSet,
    runIf: World.inState(Mode, 'race'),
  },
)

const myPlugin = World.plugin('gameplay', (world) => {
  world.systems(
    moveSystem,
    World.onEnter(Mode, 'race', (w) => {
      w.spawn(World.StateScoped(Mode, 'race'), Scene.Transform(), Velocity())
    }),
  )
})

const world = World.create()
world.use(Scene.defaults(), myPlugin)
world.enter(Mode, 'race')
```

| API | Behavior |
| --- | --- |
| `World.StateScoped(state, value)` | Tags an entity and its descendants to despawn automatically when exiting `value`. |
| `world.systems(a, b)` | Shorthand for registering systems in `FixedUpdate`. |
| `World.message<T>()` | Creates a per-tick multi-reader stream (`world.write(msg, data)` / `world.read(msg)`). `World.command` queues external UI input for the next tick; `World.event` notifies React via `useWorldEvent`. |
| Query filters & hooks | `World.Not(C)`, `World.Added(C)`, `World.Changed(C)`, plus `world.removed(C)` and structural hooks `world.onAdd(C, fn)` / `world.onRemove(C, fn)`. |

### Entity hierarchy

`World.Parent` stores a parent entity id (`World.entity`). `Scene.Transform` is local; `Scene.GlobalTransform` is propagated automatically in `PostUpdate` (and interpolated locally then composed hierarchically on the native render thread).

```ts
const car = world.spawn(
  Scene.Transform({ position: [0, 0.5, 0] }),
  Scene.Model({ mesh: chassisMesh, material: paint }),
  World.children(
    world.spawn(Scene.Transform({ position: [-0.8, -0.2, 1.4] }), Scene.Model({ mesh: wheelMesh, material: rubber })),
    world.spawn(Scene.Transform({ position: [0.8, -0.2, 1.4] }), Scene.Model({ mesh: wheelMesh, material: rubber })),
  ),
)

world.reparent(child, car)
world.unparent(child)
world.despawn(car) // despawns car and its children; pass { recursive: false } to detach
```

`Scene.Hidden` cascades down descendants. `world.snapshot(root?)` and `world.load(snapshot)` serialize and restore subtrees as structured-cloneable data with automatic `World.entity` id remapping.

## Unified Asset Server

Meshes, materials, textures, render targets, post effects, glTF prefabs, animation clips, audio clips, and custom app assets all return generational `u32` handles managed by `Assets`.

```ts
const catalog = Assets.pool({ cpu: 16 << 20, gpu: 64 << 20, label: 'furniture' })
const proxy = Scene.mesh(Scene.geometry.box({ size: [1, 1, 1] }))

// decodeFurniture is a top-level 'use background' function
const sofa = Scene.mesh(() => decodeFurniture(url), { pool: catalog, fallback: proxy })

world.spawn(Scene.Transform(), Scene.Model({ mesh: sofa, material: Scene.standard }))
```

| Concept | Behavior |
| --- | --- |
| Reference kinds | Explicit app holds (`Assets.hold` / `Assets.release`) and any live entity storing the handle in a `World.asset` column (or material, camera, or effect reference) keep an asset alive. |
| Data vs. loader assets | Data assets start with 1 hold so module-level assets stay valid forever. Loader assets (`() => Promise<T>`) start with 0 holds, load on first use, draw `fallback` while loading or evicted, and LRU-evict when unused and over pool budget. |
| GPU upload & inspection | CPU buffers drop after GPU upload unless retained. `Assets.info(id)` inspects `{ state, cpu, gpu, uses, holds }`, and `Assets.Event` emits `'ready' | 'evicted' | 'failed'` messages readable via `world.read(Assets.Event)`. |
| Mesh geometry | `Scene.geometry.read(mesh: number): Geometry \| undefined` copies the ready mesh in local space, including its vertex attributes and skin data. You can edit the copy and pass it to `Scene.mesh` without changing the original. If the CPU data is unavailable, it returns `undefined`. Reading never triggers a load, reads back from the GPU or substitutes a fallback mesh. |
| Custom assets | `Assets.custom(dataOrLoader, options)` and `Assets.read(id)` manage arbitrary app data under the same pools. |

## Mounting a scene

`Scene.View` only presents — lighting, sky, fog, cameras, and post effects are all entities in the world.

```tsx
import { Assets, Scene, useResource, World } from 'one/game'
import { useState } from 'react'

const Gold = World.resource(GPU.u32, 100)
const crate = Scene.mesh(Scene.geometry.box({ size: [1, 1, 1] }))

export default function PlayScreen() {
  const [{ world, camera }] = useState(() => {
    const world = World.create()
    world.use(Scene.defaults())
    const camera = world.spawn(
      Scene.Transform(Scene.lookAt([0, 3, 6], [0, 0, 0])),
      Scene.PerspectiveCamera(),
    )
    world.use(Scene.orbitControls(camera))
    world.spawn(
      Scene.Transform({ rotation: Scene.aim([-0.6, -1, 0.4]) }),
      Scene.DirectionalLight({ illuminance: 80_000 }),
      Scene.Shadow({ size: 2048 }),
    )
    world.spawn(Scene.Volume(), Scene.Sky(), Scene.Ambient(), Scene.Tonemap())
    world.spawn(
      Scene.Transform({ position: [0, 0.5, 0] }),
      Scene.Model({ mesh: crate, material: Scene.standard, color: Scene.color('#eab308') }),
    )
    return { world, camera }
  })

  const gold = useResource(world, Gold)

  return (
    <main style={{ position: 'relative', width: '100%', height: '100vh' }}>
      <Scene.View
        world={world}
        cameras={camera}
        quality={Scene.quality.high}
        style={{ position: 'absolute', inset: 0 }}
      />
      <header style={{ position: 'absolute', top: 16, left: 16, color: '#fff' }}>
        {gold} gold
      </header>
    </main>
  )
}
```

## Subpages

- [Rendering: lights, shadows, cameras, volumes, materials, post, quality](game-rendering.md)
- [Systems: input, animation, audio, physics, debug, `'use background'`](game-systems.md)
- [Shaders, Canvas, and 3D](graphics.md)
