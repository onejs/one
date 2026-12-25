---
title: "Game systems"
description: "Entity picking, input actions, camera controllers, skeletal animation, spatial 3D audio, opt-in Jolt physics, debug gizmos, live inspector, and 'use background' workers."
---

## Input, picking, and camera controllers

Pointer events, picking, and opt-in camera controllers live in the `World`, never on React callbacks or refs. On native targets, hit-testing and declarative camera controllers run natively without waiting for JS.

```typescript
Scene.Pointer: Message<Pointer> // read with world.read(Scene.Pointer)
Scene.Pickable({ shape: 'box', halfExtents: Vec3, offset?: Vec3 })
Scene.Pickable({ shape: 'plane', size: Vec2, offset?: Vec3 })
Scene.Pickable({ radius?: number, height?: number }) // upright cylinder
Scene.PointerBackground()
Scene.PointerTarget({ capture?: boolean }) // default true

// Keyboard, gamepad, and declarative semantic action maps
Input.Key: Message<{ phase: 'down' | 'up'; code: string; repeat: boolean }>
Input.keys: Resource<{ pressed(code: string): boolean; justPressed(code: string): boolean; justReleased(code: string): boolean }>
Input.Gamepad({ index?: number, deadzone?: number }) // host fills axes, triggers, buttons, connected each frame

const Controls = Input.actions({
  steer: { type: 'axis', keys: ['KeyA', 'KeyD'], gamepadAxis: 'leftX' },
  throttle: { type: 'axis', keys: ['KeyS', 'KeyW'], gamepadTriggers: true },
  jump: { type: 'button', keys: ['Space'], gamepadButton: 'south' },
})
const { steer, jump } = world.get(Controls) // steer: -1..1, jump: { pressed, justPressed, justReleased }

// Opt-in camera controller plugins
world.use(Scene.orbitControls(camera, { target, polarRange, radiusRange, rotateSpeed, zoomSpeed, autoRotate }))
world.use(Scene.followCamera(camera, targetEntity, { offset, stiffness, bank }))
world.use(Scene.flyControls(camera, { speed, lookSpeed }))
```

## Scene prefabs and GLB loading

```typescript
Scene.glb(data: ArrayBuffer): ModelViewerPart[]
Scene.glb(data: ArrayBuffer, options: { nodes: true; attribute?: string }): GlbPart[]

Scene.prefab(source: ArrayBuffer | (() => Promise<ArrayBuffer>), options?: AssetOptions & { attribute?: string }): number
Scene.Instance({ prefab: number }) // instantiates a glTF scene hierarchy as child entities
```

## Animation and skinning

```typescript
Animation.clip(tracksOrLoader, options?: AssetOptions): number
Animation.skeleton(data, options?: AssetOptions): number
Animation.Skin({ skeleton: number })
Animation.Player({ clip: number, time?: number, speed?: number, weight?: number, loop?: boolean, playing?: boolean })
Animation.Blend({ to: number, duration: number, elapsed?: number })
```

Supply `clip` with an array of tracks, a glTF clip selector, or an async loader returning either. A glTF selector is `{ glb: ArrayBuffer, animation?: string | number }`. It takes an animation name or zero-based index and defaults to the first clip. Track values target skeleton node indices, which match the node indices in an imported glTF document.

```typescript
type AnimationTrack = {
  node: number
  path: 'translation' | 'rotation' | 'scale'
  times: readonly number[] | Float32Array
  values: readonly number[] | Float32Array
  interpolation?: 'linear' | 'step' | 'cubicSpline'
}

type SkeletonData = {
  nodes: readonly {
    parent?: number
    translation?: Vec3
    rotation?: [number, number, number, number]
    scale?: Vec3
  }[]
  joints?: readonly number[]
  inverseBindMatrices?: readonly number[] | Float32Array
}
```

Keyframe times are strictly increasing seconds starting at zero or later. Each value has three lanes for translation and scale or four quaternion lanes in XYZW order for rotation. Cubic spline tracks store an incoming tangent, value, and outgoing tangent at each key. Skeleton roots omit `parent`. The joint list defaults to the node array order, and its optional inverse bind matrices are concatenated in column-major order. Missing bind matrices use identity.

A mesh created with `Scene.mesh` can supply `skin: { joints: Uint16Array, weights: Float32Array }` with four joint indices and four weights per vertex. Attach `Skin` to the model and `Player` to the same entity or an ancestor. `Scene.prefab` imports `JOINTS_0`, `WEIGHTS_0`, and inverse bind matrices and attaches `Skin` automatically. The instance transform places the skinned primitives independently of the glTF mesh node's transform.

```ts
import { Animation, Scene, World } from 'one/game'

export function spawnCharacter(glb: ArrayBuffer) {
  const world = World.create({ plugins: [Scene.defaults()] })
  const walk = Animation.clip({ glb, animation: 'Walk' })
  const run = Animation.clip({ glb, animation: 'Run' })
  const character = world.spawn(
    Scene.Transform(),
    Scene.Instance({ prefab: Scene.prefab(glb) }),
    Animation.Player({ clip: walk }),
  )

  return {
    world,
    run: () => world.add(character, Animation.Blend({ to: run, duration: 0.25 })),
  }
}
```

Playback defaults to time zero, speed and weight one, looping and playing. Set `time` to seek, use negative speed to play backward, and use `playing: false` to freeze the pose and crossfade clock. `weight` mixes the animated pose with the rest pose. A blend starts the target clip at its beginning for forward playback or its end for reverse playback. When the fade finishes, the target clip and its current time become the player's clip and time, and the engine removes `Blend`. Durations are in seconds, and zero switches clips immediately.

The C++ frame core evaluates keyframes and crossfades. The shared renderer skins vertices in the color, reflection, and shadow passes.

## Spatial 3D audio

Game audio uses `GlobalTransform` for source positions and listener position and orientation. It runs through Web Audio on web and `AVAudioEngine` on iOS. Install `Scene.defaults()` on the world to run audio updates. Browsers start audio after a user gesture.

```typescript
Audio.clip(sourceOrLoader: ArrayBuffer | string | (() => Promise<ArrayBuffer | string>), options?: AssetOptions): number
Audio.Listener({ gain?: number })
Audio.Source({ clip, volume?, pitch?, loop?, playing?, spatial?, refDistance?, maxDistance?, rolloff?, bus? })
Audio.Bus: Resource<{ master: number; sfx: number; music: number; ambient: number; ui: number }>
Audio.play(world, clip, { at?, volume?, pitch?, bus? }): number
```

`Audio.clip` accepts encoded audio bytes, a URL, or an async loader for either. Clips use the asset server's pools and fallbacks. Mono and stereo WAV work on both targets.

Add `Audio.Listener()` to a camera or another entity. When there are multiple listeners, audio uses the one in the lowest live entity slot. The default listener sits at the origin, faces +Z, and has gain 1.

Sources start with `playing` and `spatial` enabled on the `sfx` bus. Volume and pitch default to 1. Pitch is playback rate, from 0.25 to 4. Spatial sources use inverse-distance attenuation with `refDistance` 1, `maxDistance` 10,000, and `rolloff` 1 by default. `maxDistance` caps the distance used for attenuation. Change `clip`, `loop`, or `spatial` to restart a playing source. Set `playing` to `false` to stop it and back to `true` to play it from the beginning.

Bus and listener gains range from 0 to 1 and default to 1. Use `world.set(Audio.Bus, { ...world.get(Audio.Bus), music: 0.4 })` to change a bus. Master gain applies to every voice. `Audio.play` queues a one-shot and returns its request ID within the world. Pass `at: [x, y, z]` for a spatial one-shot. Omitting `at` plays it through the same mix in stereo.

## Opt-in physics

Import `one/game/physics` to add Jolt rigid bodies to a world. An app carries Jolt only when it imports this module, and loads it the first time a world installs the plugin: a separate Wasm file on the web, and a separate library in the iOS and Android app.

```ts
import { Scene } from 'one/game'
import { Physics } from 'one/game/physics'

world.use(Physics.plugin({ gravity: [0, -9.81, 0] }))

world.spawn(
  Scene.Transform({ position: [0, 5, 0] }),
  Physics.RigidBody({ type: 'dynamic', mass: 1200 }),
  Physics.Collider({ shape: 'box', size: [1.8, 0.9, 4.2], friction: 0.7 }),
  Physics.Velocity(),
)

const hit = Physics.raycast(world, ray, { maxDistance: 100 })
for (const c of world.read(Physics.Collision)) { /* a, b, phase, point, normal, impulse */ }
```

| API | Behavior |
| --- | --- |
| `Physics.plugin({ gravity })` | Runs in `FixedUpdate` in the `physics` system set. Gravity defaults to `[0, -9.81, 0]` m/s². Use `after: World.set('physics')` to read the new poses and contacts from another fixed system. |
| `Physics.RigidBody({ type, mass })` | Supports `dynamic`, `static`, and `kinematic` bodies. Dynamic mass defaults to 1 kg. Assign `Scene.Transform` and `Physics.Collider` to the same root entity; transform position and rotation place the body in world space, and collider dimensions are independent of visual scale. |
| `Physics.Collider({ shape, size, radius, height, friction, restitution })` | Supports `box` (`size` defaults to `[1, 1, 1]`), `sphere` (`radius` defaults to `0.5`), upright `capsule` (same radius, 1 m cylindrical `height`), and `plane` (static surface through the transform origin with local normal `[0, 1, 0]` and 1,000 m half extent). `friction` defaults to `0.5` and `restitution` defaults to `0`. |
| `Physics.Velocity({ linear, angular })` | Optional. Starts at zero in m/s and rad/s. Jolt writes back the pose and velocity of moving bodies on each fixed tick, and editing the pose repositions the body at the next step. |
| `Physics.raycast(world, ray, { maxDistance })` | Returns the nearest `{ entity, point, normal, distance }` from the latest physics step, or `null` for a miss or before the first completed step. The browser starts simulating once Wasm finishes loading. |
| `world.read(Physics.Collision)` | Yields `begin`, `persist`, and `end` messages for active contacts. The world-space normal points from `a` to `b`, and `impulse` estimates the normal impulse in kg·m/s (`0` on `end`). Jolt can end an active contact when bodies go to sleep. |

Rigid bodies, colliders, and velocities are numeric components in `world.snapshot()`. A restored world with the physics plugin creates fresh Jolt bodies from those columns.

## Debug gizmos and live inspector

```typescript
Debug.line(world, from, to, color?)
Debug.ray(world, ray, length?, color?)
Debug.box(world, center, size, rotation?, color?)
Debug.sphere(world, center, radius, color?)
Debug.axes(world, transform, size?)
Debug.grid(world, { size, step, color? })

// Dev-only subpath (0 bytes in production)
import { Inspector } from 'one/game/inspector'
world.use(Inspector.plugin())
<Inspector.Panel world={world} />
```

## `'use background'` workers

Because every component column is numeric and every handle is a `u32`, world snapshots (`world.snapshot`), geometry typed arrays, textures, and level generation results structured-clone and transfer cleanly across `'use background'` workers. Asset loaders plug straight into `'use background'` functions without passing a live `World` across threads.
