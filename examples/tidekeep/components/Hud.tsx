import './tidekeep.css'
import { One } from 'one'
import { useResource, useWorldEvent, type World } from 'one/game'
import { useCallback, useState, useSyncExternalStore } from 'react'
import bellArt from '../assets/tower-bell.png'
import coralArt from '../assets/tower-coral.png'
import harpoonArt from '../assets/tower-harpoon.png'
import lanternArt from '../assets/tower-lantern.png'
import * as C from '../game/components'
import { clearReward, towers, upgradeCost, waves } from '../game/rules'
import { towerSpec } from '../game/tidekeep'

type GameWorld = ReturnType<typeof World.create>

export const portraits = [lanternArt, harpoonArt, coralArt, bellArt]
const cls = (...names: (string | false | undefined)[]) => names.filter(Boolean).join(' ')

export function Status({
  world,
  speed,
  onSpeed,
  onPause,
}: {
  world: GameWorld
  speed: number
  onSpeed: () => void
  onPause: () => void
}) {
  const lives = useResource(world, C.Lives)
  const coins = useResource(world, C.Coins)
  const wave = useResource(world, C.Wave)
  const running = Boolean(useResource(world, C.Running))
  const remaining = useResource(world, C.Remaining)
  const size = useResource(world, C.WaveSize)
  // each hit on the lamp replays a short flash; a crowd arriving together is one flash
  const [hit, setHit] = useState(0)
  useWorldEvent(world, C.Leaked, () =>
    setHit((last) => (Date.now() - last > 450 ? Date.now() : last)),
  )
  // between waves the bar shows the nights kept; by night, the creatures turned back
  const night = running ? wave + 1 : wave + 2
  const progress = running
    ? 1 - remaining / Math.max(1, size)
    : Math.max(0, wave + 1) / waves.length
  return (
    <header className="top">
      <section className="glass status">
        <div className="night">
          <span className="night-title">
            Night {Math.min(night, waves.length)}
            <span className="night-title-count"> of {waves.length}</span>
          </span>
          <div className="track">
            <div className="track-fill" style={{ width: `${progress * 100}%` }} />
          </div>
        </div>
        <span
          key={hit}
          className={cls('stat', lives < 40 && 'stat-hurt', hit > 0 && 'stat-hit')}
          aria-label={`Lamp, ${lives} of 100`}
        >
          <span className="lamp-icon" />
          {lives}
        </span>
        <span className="stat" aria-label={`${coins} coins`}>
          <span className="coin-icon" />
          {coins}
        </span>
      </section>
      <button
        type="button"
        className="glass round"
        aria-label={`Game speed, ${speed} times`}
        onClick={onSpeed}
      >
        {speed}×
      </button>
      <button type="button" className="glass round" aria-label="Pause" onClick={onPause}>
        <span className="pause-icon">
          <span className="pause-bar" />
          <span className="pause-bar" />
        </span>
      </button>
    </header>
  )
}

function Dock({ world }: { world: GameWorld }) {
  const build = useResource(world, C.BuildSelection)
  const getAffordability = () => {
    const coins = world.get(C.Coins)
    return C.towerKinds.reduce(
      (mask, kind, index) => (coins >= towers[kind].cost ? mask | (1 << index) : mask),
      0,
    )
  }
  const affordability = useSyncExternalStore(
    useCallback((change: () => void) => world.watch(C.Coins, change), [world]),
    getAffordability,
    getAffordability,
  )
  return (
    <nav className="glass dock" aria-label="Towers">
      {C.towerKinds.map((name, kind) => {
        const selected = build === kind
        const spec = towers[name]
        return (
          <button
            key={name}
            type="button"
            aria-label={`${spec.name}, ${spec.cost} coins`}
            aria-pressed={selected}
            className={cls(
              'slot',
              selected && 'slot-selected',
              !(affordability & (1 << kind)) && 'slot-short',
            )}
            onClick={() => {
              world.set(C.BuildSelection, selected ? -1 : kind)
              One.Haptics.selection()
            }}
          >
            <img className="slot-art" src={portraits[kind]} alt="" />
            <span className="slot-name">{spec.name.split(' ').at(-1)}</span>
            <span className="slot-cost">
              <span className="coin-icon small-coin" />
              {spec.cost}
            </span>
          </button>
        )
      })}
    </nav>
  )
}

function Inspector({
  world,
  focus,
}: {
  world: GameWorld
  focus: { tower: number; kind: number; level: number }
}) {
  const coins = useResource(world, C.Coins)
  const spec = towerSpec(focus.kind)
  const upgradable = focus.level < 3 && spec.damage > 0
  const cost = upgradeCost(C.towerKinds[focus.kind], focus.level)
  const refund = world.alive(focus.tower)
    ? Math.floor(world.entity(focus.tower).get(C.Tower).spent * 0.7)
    : 0
  return (
    <section
      className="glass inspector"
      aria-label={`${spec.name}, level ${focus.level}`}
    >
      <img className="inspector-art" src={portraits[focus.kind]} alt="" />
      <div className="inspector-text">
        <span className="inspector-title">
          {spec.name}
          {spec.damage > 0 && (
            <span className="pips" aria-hidden="true">
              {[1, 2, 3].map((level) => (
                <span
                  key={level}
                  className={cls('pip', level <= focus.level && 'pip-on')}
                />
              ))}
            </span>
          )}
        </span>
        <span className="inspector-blurb">{spec.blurb}</span>
      </div>
      <div className="actions">
        {upgradable && (
          <button
            type="button"
            className={cls('action', 'action-primary', coins < cost && 'action-disabled')}
            aria-label={`Upgrade for ${cost} coins`}
            onClick={() => world.send(C.Upgrade, { tower: focus.tower })}
          >
            Upgrade
            <span className="coin-icon small-coin" />
            {cost}
          </button>
        )}
        <button
          type="button"
          className="action"
          aria-label={`Sell for ${refund} coins`}
          onClick={() => {
            world.send(C.Sell, { tower: focus.tower })
            One.Haptics.impact('light')
          }}
        >
          Sell
          <span className="coin-icon small-coin" />
          {refund}
        </button>
      </div>
    </section>
  )
}

export function Controls({ world }: { world: GameWorld }) {
  const wave = useResource(world, C.Wave)
  const running = Boolean(useResource(world, C.Running))
  const focus = useResource(world, C.Focus)
  const [built, setBuilt] = useState(false)
  useWorldEvent(world, C.Built, () => setBuilt(true))
  return (
    <footer className="bottom">
      {wave < 0 && !built && (
        <span className="glass hint-text build-hint">Tap the island to build</span>
      )}
      <button
        type="button"
        inert={running}
        className={cls('cta', running && 'cta-hidden')}
        onClick={() => {
          world.send(C.SendWave, {})
          One.Haptics.impact('heavy')
        }}
      >
        {wave < 0 ? 'Begin the first night' : `Begin night ${wave + 2}`}
      </button>
      {focus ? (
        <Inspector key={focus.tower} world={world} focus={focus} />
      ) : (
        <Dock world={world} />
      )}
    </footer>
  )
}

type Banner = { key: number; title: string; detail?: string; warning?: boolean }

/** the big moments: night falls, dawn breaks, the tide rises */
export function Banners({ world }: { world: GameWorld }) {
  const [banner, setBanner] = useState<Banner | null>(null)
  const [hint, setHint] = useState(0)
  useWorldEvent(world, C.WaveStarted, ({ wave }) => {
    setBanner({
      key: Date.now(),
      title: wave + 1 === waves.length ? 'The last night' : `Night ${wave + 1}`,
      detail: wave === 0 ? 'Only what the light touches can be fought' : undefined,
    })
    if (wave < 2) setHint(Date.now())
  })
  useWorldEvent(world, C.Cleared, ({ wave }) => {
    if (wave + 1 < waves.length)
      setBanner({ key: Date.now(), title: 'Dawn', detail: `+${clearReward(wave)} coins` })
  })
  useWorldEvent(world, C.Risen, () =>
    setBanner({
      key: Date.now(),
      title: 'The leviathan rises',
      detail: 'Hold the light on it',
      warning: true,
    }),
  )
  useWorldEvent(world, C.Flooded, ({ drowned }) =>
    setBanner((current) => ({
      key: current?.key ?? Date.now(),
      title: current?.title ?? 'Dawn',
      detail:
        drowned > 0
          ? `The tide rises and takes ${drowned === 1 ? 'a tower' : `${drowned} towers`}`
          : 'The tide rises',
      warning: true,
    })),
  )
  return (
    <>
      {banner && (
        <div key={banner.key} className="banner" aria-live="polite">
          <span className="banner-title">{banner.title}</span>
          {banner.detail && (
            <span className={cls('banner-detail', banner.warning && 'banner-warning')}>
              {banner.detail}
            </span>
          )}
        </div>
      )}
      {hint > 0 && (
        <div key={hint} className="hint">
          <span className="glass hint-text">Drag to steer the light</span>
        </div>
      )}
    </>
  )
}

export function PauseCard({
  onResume,
  onRestart,
  onLeave,
}: {
  onResume: () => void
  onRestart: () => void
  onLeave: () => void
}) {
  return (
    <div className="veil">
      <section className="glass card" aria-label="Paused">
        <h2 className="card-title">Paused</h2>
        <div className="card-buttons">
          <button
            type="button"
            className="card-button card-button-primary"
            onClick={onResume}
          >
            Resume
          </button>
          <button type="button" className="card-button" onClick={onRestart}>
            Start over
          </button>
          <button type="button" className="card-button" onClick={onLeave}>
            Back to shore
          </button>
        </div>
      </section>
    </div>
  )
}

export function EndCard({
  world,
  onRestart,
  onLeave,
}: {
  world: GameWorld
  onRestart: () => void
  onLeave: () => void
}) {
  const won = world.get(C.Over) === 1
  return (
    <div className="veil">
      <section className="glass card">
        <h2 className="card-title">{won ? 'The light holds' : 'The lamp goes dark'}</h2>
        <div className="card-stats">
          <div className="card-stat">
            <span className="card-stat-value">
              {won ? waves.length : world.get(C.Wave)}
            </span>
            <span className="card-stat-label">Nights kept</span>
          </div>
          <div className="card-stat">
            <span className="card-stat-value">{world.get(C.TurnedBack)}</span>
            <span className="card-stat-label">Turned back</span>
          </div>
          <div className="card-stat">
            <span className="card-stat-value">{world.get(C.Lives)}</span>
            <span className="card-stat-label">Lamp</span>
          </div>
        </div>
        <div className="card-buttons">
          <button
            type="button"
            className="card-button card-button-primary"
            onClick={onRestart}
          >
            Play again
          </button>
          <button type="button" className="card-button" onClick={onLeave}>
            Back to shore
          </button>
        </div>
      </section>
    </div>
  )
}
