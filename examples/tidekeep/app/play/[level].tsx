import { One, useParams, useRouter } from 'one'
import { Scene, useResource, useWorldEvent, World } from 'one/game'
import { useCallback, useEffect, useState, useSyncExternalStore } from 'react'
import bellArt from '../../assets/tower-bell.png'
import coralArt from '../../assets/tower-coral.png'
import harpoonArt from '../../assets/tower-harpoon.png'
import lanternArt from '../../assets/tower-lantern.png'
import { WaveGlass } from '../../components/WaveGlass'
import { BoulderReady, DropBoulder } from '../../game/boulder'
import * as C from '../../game/components'
import { levels } from '../../game/levels'
import { towers, upgradeCost, waves } from '../../game/rules'
import { createTidekeep, towerSpec } from '../../game/tidekeep'
import type { CSSProperties } from 'one/jsx'

const portraits = [lanternArt, harpoonArt, coralArt, bellArt]

export function generateStaticParams() {
  return levels.map(({ id }) => ({ level: id }))
}

const glass: CSSProperties = {
  backgroundColor: 'rgba(255, 252, 240, 0.22)',
  backdropFilter: 'blur(18px) saturate(1.6)',
  border: '1px solid rgba(255, 255, 255, 0.35)',
  borderRadius: 22,
  color: '#fffaf0',
  boxShadow: '0 6px 24px rgba(10, 20, 40, 0.25)',
  textShadow: '0 1px 3px rgba(20, 30, 50, 0.45)',
}

function GameButton({
  label,
  accessibilityLabel,
  style,
  onPress,
}: {
  label: string
  accessibilityLabel?: string
  style: CSSProperties
  onPress: () => void
}) {
  return (
    <button
      type="button"
      aria-label={accessibilityLabel}
      onClick={onPress}
      style={{
        ...glass,
        height: 44,
        padding: 0,
        display: 'flex',
        alignItems: 'center',
        justifyContent: 'center',
        fontFamily: 'system-ui',
        fontSize: 16,
        fontWeight: '700',
        ...style,
      }}
    >
      {label}
    </button>
  )
}

type GameWorld = ReturnType<typeof World.create>

function Status({ world }: { world: GameWorld }) {
  const lives = useResource(world, C.Lives)
  const coins = useResource(world, C.Coins)
  const wave = useResource(world, C.Wave)
  const tide = useResource(world, C.Tide)
  const active = Boolean(useResource(world, C.Running))
  return (
    <section
      style={{
        ...glass,
        backgroundColor: 'rgba(25, 30, 56, 0.22)',
        position: 'absolute',
        top: 62,
        left: 12,
        right: 124,
        height: 44,
        padding: '0 11px',
        display: 'flex',
        alignItems: 'center',
        justifyContent: 'space-between',
        gap: 8,
        whiteSpace: 'nowrap',
        fontSize: 14,
        fontWeight: '700',
        fontVariantNumeric: 'tabular-nums',
      }}
    >
      <WaveGlass wave={wave} total={waves.length} tide={tide} active={active} />
      <span style={statusLabel}>♥ {lives}</span>
      <span style={statusLabel}>◉ {coins}</span>
      <span style={statusLabel}>
        Wave {Math.max(0, wave + 1)}/{waves.length}
      </span>
      <span style={statusLabel}>Tide {tide}</span>
    </section>
  )
}

const statusLabel: CSSProperties = { position: 'relative', zIndex: 1 }

function TowerTray({
  world,
  build,
  onSelect,
}: {
  world: GameWorld
  build: number
  onSelect: (kind: number) => void
}) {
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
    <footer
      style={{
        position: 'absolute',
        left: 12,
        right: 12,
        bottom: 92,
        display: 'flex',
        justifyContent: 'space-between',
      }}
    >
      {C.towerKinds.map((name, kind) => {
        const active = build === kind
        const spec = towers[name]
        return (
          <button
            key={name}
            aria-label={`${spec.name}, ${spec.cost} coins`}
            onClick={() => {
              onSelect(active ? -1 : kind)
              One.Haptics.selection()
            }}
            style={{
              ...glass,
              width: 88,
              height: 92,
              padding: 0,
              display: 'flex',
              flexDirection: 'column',
              alignItems: 'center',
              justifyContent: 'center',
              borderRadius: 18,
              borderWidth: active ? 2 : 1,
              borderColor: active ? '#ffd27a' : 'rgba(255,255,255,0.35)',
              backgroundColor: active
                ? 'rgba(255, 210, 122, 0.32)'
                : glass.backgroundColor,
              opacity: affordability & (1 << kind) ? 1 : 0.55,
            }}
          >
            <img src={portraits[kind]} alt="" style={{ width: 54, height: 54 }} />
            <span
              style={{
                fontSize: 13,
                fontWeight: '700',
                color: '#fffaf0',
                whiteSpace: 'nowrap',
              }}
            >
              ◉ {spec.cost}
            </span>
          </button>
        )
      })}
    </footer>
  )
}

function WaveControl({ world }: { world: GameWorld }) {
  const wave = useResource(world, C.Wave)
  const running = useResource(world, C.Running)
  const over = useResource(world, C.Over)
  const ready = useResource(world, BoulderReady)
  const canDrop = running && ready
  const usable = !over && (!running || canDrop)
  return (
    <div
      inert={!usable}
      style={{
        position: 'absolute',
        left: 12,
        right: 12,
        bottom: 30,
        opacity: usable ? 1 : 0,
      }}
    >
      <GameButton
        label={
          running
            ? 'Drop boulder'
            : wave < 0
              ? 'Send the first wave'
              : `Send wave ${wave + 2}`
        }
        style={{ width: '100%', height: 52 }}
        onPress={() => {
          if (running) world.send(DropBoulder, {})
          else world.send(C.SendWave, {})
          One.Haptics.impact('heavy')
        }}
      />
    </div>
  )
}

const BuildChoice = World.resource('js', 1)

export default function Play() {
  const { level = '1' } = useParams<{ level: string }>()
  const router = useRouter()
  const [seed, setSeed] = useState(7)
  const [game, setGame] = useState(() => createTidekeep({ level: Number(level), seed }))
  const { world, camera } = game
  const [build, setBuild] = useState(1)
  const [speed, setSpeed] = useState(1)
  const [paused, setPaused] = useState(false)

  useEffect(() => {
    world.set(BuildChoice, build)
  }, [world, build])

  useEffect(() => {
    // handle taps on pickable tiles/towers via the World's Scene.Pointer event stream
    let downX = 0
    let downY = 0
    let downTarget: number | null = null
    const tapSystem = World.system(
      (w) => {
        for (const e of w.read(Scene.Pointer)) {
          if (e.phase === 'down') {
            downX = e.viewport[0]
            downY = e.viewport[1]
            downTarget = e.hit?.entity ?? null
          } else if (e.phase === 'up') {
            if (Math.hypot(e.viewport[0] - downX, e.viewport[1] - downY) >= 10) {
              downTarget = null
              continue
            }
            const entity = downTarget
            downTarget = null
            if (entity && w.alive(entity)) {
              const hit = w.entity(entity)
              if (hit.has(C.Tower) || hit.has(C.Tile)) {
                w.send(C.Tap, {
                  tile: hit.has(C.Tower) ? hit.get(C.Tower).tile : hit.get(C.Tile).index,
                  build: w.get(BuildChoice),
                })
                continue
              }
            }
            w.send(C.Unfocus, {})
          }
        }
      },
      { schedule: World.Schedule.PreUpdate },
    )
    world.use(World.plugin('tidekeep:tap', (w) => w.systems(tapSystem)))
  }, [world])

  const over = useResource(world, C.Over)
  const focus = useResource(world, C.Focus)

  useWorldEvent(world, C.Built, () => One.Haptics.impact('medium'))
  useWorldEvent(world, C.Rejected, () => One.Haptics.notification('error'))
  useWorldEvent(world, C.Focused, () => One.Haptics.selection())
  useWorldEvent(world, C.Upgraded, () => One.Haptics.impact('rigid'))
  useWorldEvent(world, C.Pulsed, () => One.Haptics.impact('soft'))
  useWorldEvent(world, C.Leaked, () => One.Haptics.notification('warning'))
  useWorldEvent(world, C.Flooded, () => One.Haptics.impact('heavy'))
  useWorldEvent(world, C.Cleared, () => One.Haptics.notification('success'))
  useWorldEvent(world, C.Killed, ({ kind }) => kind === 3 && One.Haptics.impact('heavy'))
  useWorldEvent(world, C.Ended, ({ won }) =>
    One.Haptics.notification(won ? 'success' : 'error'),
  )

  const focusSpec = focus && towerSpec(focus.kind)

  return (
    <main
      style={{
        position: 'absolute',
        inset: 0,
        backgroundColor: '#f7b979',
        overflow: 'hidden',
        fontFamily: 'system-ui',
      }}
    >
      <Scene.View
        world={world}
        cameras={camera}
        quality={Scene.quality.high}
        style={{ position: 'absolute', inset: 0, width: '100%', height: '100%' }}
      />

      <Status world={world} />

      <nav style={{ position: 'absolute', top: 62, right: 12, display: 'flex', gap: 8 }}>
        <GameButton
          label={`${speed}×`}
          accessibilityLabel={`Game speed, ${speed} times`}
          style={{ width: 48 }}
          onPress={() => {
            const next = speed === 1 ? 2 : speed === 2 ? 3 : 1
            world.setSpeed(next)
            setSpeed(next)
          }}
        />
        <GameButton
          label={paused ? '▶' : 'II'}
          accessibilityLabel={paused ? 'Resume' : 'Pause'}
          style={{ width: 44 }}
          onPress={() => {
            world.setPaused(!paused)
            setPaused(!paused)
          }}
        />
      </nav>

      {focus && focusSpec && (
        <aside
          style={{
            ...glass,
            position: 'absolute',
            left: 16,
            right: 16,
            bottom: 196,
            padding: 14,
            display: 'flex',
            alignItems: 'center',
            gap: 12,
          }}
        >
          <img src={portraits[focus.kind]} alt="" style={{ width: 56, height: 56 }} />
          <div style={{ flex: 1 }}>
            <div style={{ fontSize: 17, fontWeight: '700' }}>
              {focusSpec.name} · Level {focus.level}
            </div>
            <div style={{ fontSize: 13, opacity: 0.85 }}>{focusSpec.blurb}</div>
          </div>
          {focus.level < 3 && focusSpec.damage > 0 && (
            <GameButton
              label={`Up ◉${upgradeCost(C.towerKinds[focus.kind], focus.level)}`}
              style={{ width: 104 }}
              onPress={() => world.send(C.Upgrade, { tower: focus.tower })}
            />
          )}
          <GameButton
            label="Sell"
            style={{ width: 64 }}
            onPress={() => {
              world.send(C.Sell, { tower: focus.tower })
              One.Haptics.impact('light')
            }}
          />
        </aside>
      )}

      <TowerTray world={world} build={build} onSelect={setBuild} />
      <WaveControl world={world} />

      <div
        inert={!over}
        style={{
          position: 'absolute',
          inset: 0,
          display: 'flex',
          flexDirection: 'column',
          alignItems: 'center',
          justifyContent: 'center',
          gap: 18,
          opacity: over ? 1 : 0,
          backgroundColor: 'rgba(12, 16, 40, 0.45)',
        }}
      >
        <h2 style={{ margin: 0, fontSize: 44, fontWeight: '800', color: '#fffaf0' }}>
          {over === 1 ? 'The light holds' : 'The lamp goes dark'}
        </h2>
        <GameButton
          label="Play again"
          style={{ width: 220, height: 52 }}
          onPress={() => {
            setSeed(seed + 1)
            setGame(createTidekeep({ level: Number(level), seed: seed + 1 }))
            setSpeed(1)
            setPaused(false)
          }}
        />
        <GameButton
          label="Back to shore"
          style={{ width: 220 }}
          onPress={() => router.back()}
        />
      </div>
    </main>
  )
}
