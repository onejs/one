import * as d from 'typegpu/data'
import { sceneHooks } from './scene/input'
import {
  boolField,
  component,
  message,
  resource,
  type Message,
  type Resource,
  type World,
} from './world'

export type KeyEvent = {
  readonly phase: 'down' | 'up'
  readonly code: string
  readonly repeat: boolean
}

/** keyboard events in arrival order, by `KeyboardEvent.code` */
export const Key: Message<KeyEvent> = message<KeyEvent>()

export type Keys = {
  pressed(code: string): boolean
  justPressed(code: string): boolean
  justReleased(code: string): boolean
}

class KeyState implements Keys {
  readonly held = new Set<string>()
  readonly down = new Set<string>()
  readonly up = new Set<string>()
  pressed(code: string) {
    return this.held.has(code)
  }
  justPressed(code: string) {
    return this.down.has(code)
  }
  justReleased(code: string) {
    return this.up.has(code)
  }
}

/** held keys this tick, plus the keys that went down or up since the last tick */
export const keys: Resource<Keys> = resource<Keys>('js', new KeyState())

// w3c standard gamepad order; bit i of Gamepad.buttons is button i
const buttonNames = [
  'south',
  'east',
  'west',
  'north',
  'leftShoulder',
  'rightShoulder',
  'leftTrigger',
  'rightTrigger',
  'select',
  'start',
  'leftStick',
  'rightStick',
  'up',
  'down',
  'left',
  'right',
  'home',
] as const
const axisNames = ['leftX', 'leftY', 'rightX', 'rightY'] as const
export type GamepadButton = (typeof buttonNames)[number]
export type GamepadAxis = (typeof axisNames)[number]

/** live state of the connected gamepad at `index`, filled by the host every frame */
export const Gamepad = component(
  {
    index: d.u32,
    deadzone: d.f32,
    axes: d.vec4f,
    triggers: d.vec2f,
    buttons: d.u32,
    connected: boolField,
  },
  { deadzone: 0.15 },
)

type GamepadSample = {
  readonly index: number
  readonly axes: readonly [number, number, number, number]
  readonly triggers: readonly [number, number]
  readonly buttons: number
}
// one host gamepad reading per frame
const GamepadInput: Message<GamepadSample> = message<GamepadSample>()

export type ActionMap = Readonly<
  Record<
    string,
    | {
        type: 'axis'
        keys?: readonly [string, string]
        gamepadAxis?: GamepadAxis
        gamepadTriggers?: boolean
      }
    | { type: 'button'; keys?: readonly string[]; gamepadButton?: GamepadButton }
  >
>
export type ButtonState = {
  pressed: boolean
  justPressed: boolean
  justReleased: boolean
}
export type ActionValues<M extends ActionMap> = {
  readonly [K in keyof M]: M[K] extends { type: 'axis' } ? number : Readonly<ButtonState>
}

type Values = Record<string, number | ButtonState>
const actionMaps: { map: ActionMap; res: Resource<Values> }[] = []

/** semantic actions from keys and the first connected `Gamepad` entity; read with `world.get(actions)` */
export function actions<const M extends ActionMap>(map: M): Resource<ActionValues<M>>
export function actions(map: ActionMap): Resource<Values> {
  const initial: Values = {}
  for (const name in map)
    initial[name] =
      map[name].type === 'axis'
        ? 0
        : { pressed: false, justPressed: false, justReleased: false }
  const res = resource('js', initial)
  actionMaps.push({ map, res })
  return res
}

type ActivePad = { axes: number[]; triggers: number[]; buttons: number }

const deadzone = (value: number, zone: number) => (Math.abs(value) < zone ? 0 : value)

// folds this tick's Key and GamepadInput messages into keys, Gamepad and actions
function update(world: World) {
  const held = world.get(keys)
  const state = held instanceof KeyState && held !== keys.initial ? held : new KeyState()
  if (state !== held) world.set(keys, state)
  state.down.clear()
  state.up.clear()
  const samples = world.read(GamepadInput)
  let pad: ActivePad | undefined
  for (const row of world.query(Gamepad)) {
    const g = row.get(Gamepad)
    const sample = samples.find((s) => s.index === g.index)
    g.connected = !!sample
    const axes = sample ? sample.axes.map((v) => deadzone(v, g.deadzone)) : [0, 0, 0, 0]
    const triggers = sample ? [...sample.triggers] : [0, 0]
    g.axes.set(axes[0], axes[1], axes[2], axes[3])
    g.triggers.set(triggers[0], triggers[1])
    g.buttons = sample?.buttons ?? 0
    if (sample && !pad) pad = { axes, triggers, buttons: g.buttons }
  }

  // a whole tap can arrive between ticks. fold the bindings in event order
  // so a second key for an already held action does not fire it again.
  const events = world.read(Key)
  for (let i = 0; i < Math.max(1, events.length); i++) {
    const event = events[i]
    if (event && !event.repeat) {
      const { phase, code } = event
      if (phase === 'down') {
        state.held.add(code)
        state.down.add(code)
      } else if (state.held.delete(code)) state.up.add(code)
    }
    updateActions(world, state, pad, i === 0)
  }
}

function updateActions(
  world: World,
  state: KeyState,
  pad: ActivePad | undefined,
  first: boolean,
) {
  for (const { map, res } of actionMaps) {
    let values = world.get(res)
    if (values === res.initial) world.set(res, (values = structuredClone(values)))
    for (const name in map) {
      const action = map[name]
      if (action.type === 'axis') {
        const [neg, pos] = action.keys ?? []
        const key =
          (pos && state.pressed(pos) ? 1 : 0) - (neg && state.pressed(neg) ? 1 : 0)
        const padValue = !pad
          ? 0
          : action.gamepadTriggers
            ? pad.triggers[1] - pad.triggers[0]
            : action.gamepadAxis
              ? pad.axes[axisNames.indexOf(action.gamepadAxis)]
              : 0
        values[name] = Math.abs(padValue) > Math.abs(key) ? padValue : key
      } else {
        const button = values[name]
        if (typeof button === 'number') continue
        const bit = action.gamepadButton
          ? 1 << buttonNames.indexOf(action.gamepadButton)
          : 0
        const pressed =
          (action.keys ?? []).some((code) => state.pressed(code)) ||
          !!(pad && pad.buttons & bit)
        button.justPressed =
          (pressed && !button.pressed) || (!first && button.justPressed)
        button.justReleased =
          (!pressed && button.pressed) || (!first && button.justReleased)
        button.pressed = pressed
      }
    }
  }
}

// keys reach every host as document key events (Peach routes hardware keys there); text fields keep theirs
function keyboard(world: World, signal: AbortSignal) {
  const held = new Set<string>()
  const key = (phase: 'down' | 'up', code: string, repeat = false) => {
    if (phase === 'down') held.add(code)
    else if (!held.delete(code)) return
    world.write(Key, { phase, code, repeat })
  }
  for (const type of ['keydown', 'keyup'] as const)
    document.addEventListener(
      type,
      (event) => {
        const target = event.target
        if (
          (type === 'keyup' && held.has(event.code)) ||
          !(
            target instanceof HTMLElement &&
            (target.isContentEditable || target.matches('input, textarea, select'))
          )
        )
          key(type === 'keydown' ? 'down' : 'up', event.code, event.repeat)
      },
      { signal },
    )
  window.addEventListener('blur', () => held.forEach((code) => key('up', code)), {
    signal,
  })
}

// returns a per-frame gamepad poll that reports whether pads are live
const browser: NonNullable<typeof sceneHooks.browser> = (world, wake, signal) => {
  window.addEventListener('gamepadconnected', wake, { signal })
  return () => {
    let live = false
    for (const pad of world.count(Gamepad) ? navigator.getGamepads() : []) {
      if (pad?.mapping !== 'standard') continue
      live = true
      const b = pad.buttons
      world.write(GamepadInput, {
        index: pad.index,
        axes: [pad.axes[0], pad.axes[1], pad.axes[2], pad.axes[3]],
        triggers: [b[6].value, b[7].value],
        buttons: b.reduce(
          (bits, button, i) => (button.pressed ? bits | (1 << i) : bits),
          0,
        ),
      })
    }
    return live
  }
}

// views share one keyboard listener per world. native gamepads arrive as [index, lx, ly, rx, ry, lt, rt, buttons].
const native: NonNullable<typeof sceneHooks.native> = (world, signal) => {
  keyboard(world, signal)
  return (drain) => {
    if (!world.count(Gamepad)) return
    const values = drain()
    for (let i = 0; i < values.length; i += 8)
      world.write(GamepadInput, {
        index: values[i],
        axes: [values[i + 1], values[i + 2], values[i + 3], values[i + 4]],
        triggers: [values[i + 5], values[i + 6]],
        buttons: values[i + 7],
      })
    if (values.length) world.requestRender()
  }
}

/** @internal connects the hosts and folds input into every World at the start of each tick */
export function installInput() {
  sceneHooks.first.add(update)
  sceneHooks.browser = browser
  sceneHooks.native = native
}

/** @internal installs input into Scene.defaults() and the hosts; called once by the Input namespace */
export function createInput() {
  installInput()
  return Object.freeze({ Key, keys, Gamepad, actions })
}
