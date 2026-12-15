import { GPU, World } from 'one/game'
import type { RouteInput } from './island'

export const towerKinds = ['lantern', 'harpoon', 'coral', 'bell'] as const
export const enemyKinds = ['crab', 'wisp', 'lurker', 'leviathan'] as const

export const Tile = World.component({ index: GPU.u32 }, undefined, 'Tile')
export const Tower = World.component(
  {
    kind: GPU.u32,
    level: GPU.u32,
    tile: GPU.u32,
    reach: GPU.f32,
    cooldown: GPU.f32,
    spent: GPU.f32,
    head: GPU.u32,
    aim: GPU.f32,
    swing: GPU.f32,
    /** 1 at the moment of a shot, easing to 0: the head's recoil */
    kick: GPU.f32,
    age: GPU.f32,
    /** seconds since the last upgrade */
    pop: GPU.f32,
  },
  { level: 1, pop: 1 },
  'Tower',
)
export const Enemy = World.component(
  {
    kind: GPU.u32,
    hp: GPU.f32,
    max: GPU.f32,
    slow: GPU.f32,
    target: GPU.u32,
    bar: GPU.u32,
    /** where in its gait: advances with distance walked, so feet never skate */
    phase: GPU.f32,
    flash: GPU.f32,
    /** the way it is travelling, turning toward its target at a fixed radius */
    heading: GPU.f32,
    /** speed factor, eased so a slow sets in and wears off smoothly */
    pace: GPU.f32,
    /** height of the ground under it, eased across tile steps */
    lift: GPU.f32,
    /** how hard it is turning, for banking */
    lean: GPU.f32,
    age: GPU.f32,
    lane: GPU.f32,
    stride: GPU.f32,
    /** damage from bolts still in flight, so towers do not waste shots on the doomed */
    pending: GPU.f32,
    /** how much light it stands in, 0 in the dark to 1 in the beam; towers only see the lit */
    lit: GPU.f32,
  },
  { pace: 1, stride: 1 },
  'Enemy',
)
export const Flying = World.tag('Flying')
/** a shot in flight: it follows its target and does its damage when it arrives */
export const Bolt = World.component(
  {
    target: GPU.u32,
    to: GPU.vec3f,
    speed: GPU.f32,
    damage: GPU.f32,
    slow: GPU.f32,
    blast: GPU.f32,
    pathLength: GPU.f32,
    lift: GPU.f32,
  },
  { speed: 24 },
  'Bolt',
)
export const Spark = World.component(
  { velocity: GPU.vec3f, age: GPU.f32, life: GPU.f32 },
  { life: 0.7 },
  'Spark',
)
export const Streak = World.component(
  { age: GPU.f32, length: GPU.f32 },
  undefined,
  'Streak',
)
export const Flash = World.component({ age: GPU.f32, size: GPU.f32 }, undefined, 'Flash')
export const Ring = World.component(
  { age: GPU.f32, life: GPU.f32, size: GPU.f32 },
  { life: 0.5, size: 2 },
  'Ring',
)
export const BellPulse = World.js<{ damage: number; struck: Set<number> }>('BellPulse')
export const Sinking = World.component(
  { age: GPU.f32, size: GPU.vec3f },
  undefined,
  'Sinking',
)
export const Beam = World.tag('Beam')
export const Lamp = World.tag('Lamp')
export const Portal = World.tag('Portal')
export const Water = World.tag('Water')
export const RangeRing = World.tag('RangeRing')

export const TurnedBack = World.resource(GPU.u32, 0)
export const Coins = World.resource(GPU.u32, 180)
export const Lives = World.resource(GPU.u32, 100)
export const Wave = World.resource(GPU.i32, -1)
export const Tide = World.resource(GPU.u32, 0)
export const Running = World.resource(GPU.u32, 0)
/** the tower kind a tap on an empty tile builds, or -1 to only inspect */
export const BuildSelection = World.resource(GPU.i32, 1)
/** creatures still to come or still on the island this night */
export const Remaining = World.resource(GPU.u32, 0)
export const WaveSize = World.resource(GPU.u32, 0)
/** 0 while playing, 1 won, 2 lost */
export const Over = World.resource(GPU.u32, 0)
/** 0 by day to 1 at night: each wave is a night, and dawn comes when it is cleared */
export const Night = World.resource(GPU.f32, 0)
/** the tower the player is looking at */
export const Focus = World.resource<{
  tower: number
  kind: number
  level: number
} | null>('js', null)
/** each tile's cost to reach the lighthouse, or -1 */
export const Routes = World.resource<number[]>('js', [])

export const Upgrade = World.command({ tower: GPU.u32 })
export const Sell = World.command({ tower: GPU.u32 })
export const SendWave = World.command({})
export const Route = World.command<{ revision: number; costs: number[] }>()

export const Built = World.event({ kind: GPU.u32 })
export const Rejected = World.event({})
export const Focused = World.event({})
export const Upgraded = World.event({ level: GPU.u32 })
export const Pulsed = World.event({})
export const Fired = World.event({ kind: GPU.u32 })
export const Exploded = World.event({})
/** the leviathan has surfaced at a gate */
export const Risen = World.event({})
export const Killed = World.event({ kind: GPU.u32, burned: GPU.u32 })
export const Leaked = World.event({ damage: GPU.u32 })
export const Flooded = World.event({ drowned: GPU.u32 })
export const WaveStarted = World.event({ wave: GPU.i32 })
export const Cleared = World.event({ wave: GPU.i32 })
export const Ended = World.event({ won: GPU.u32 })
export const RouteNeeded = World.event<{ revision: number; input: RouteInput }>()
