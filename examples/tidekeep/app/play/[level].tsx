import { One, useParams, useRouter } from 'one'
import { Scene, useResource, useWorldEvent } from 'one/game'
import { useRef, useState } from 'react'
import { Banners, Controls, EndCard, PauseCard, Status } from '../../components/Hud'
import * as C from '../../game/components'
import { levels } from '../../game/levels'
import { createTidekeep } from '../../game/tidekeep'

// a slow graphics card gets a softer picture instead of a slow night
const quality = { ...Scene.quality.high, dynamicScale: { min: 0.4, frameMs: 17 } }

export function generateStaticParams() {
  return levels.map(({ id }) => ({ level: id }))
}

export default function Play() {
  const { level = '1' } = useParams<{ level: string }>()
  const router = useRouter()
  const [seed, setSeed] = useState(7)
  const [game, setGame] = useState(() => createTidekeep({ level: Number(level), seed }))
  const { world, camera } = game
  const over = useResource(world, C.Over)
  const [speed, setSpeed] = useState(1)
  const [paused, setPaused] = useState(false)

  useWorldEvent(world, C.Built, () => One.Haptics.impact('medium'))
  useWorldEvent(world, C.Rejected, () => One.Haptics.notification('error'))
  useWorldEvent(world, C.Focused, () => One.Haptics.selection())
  useWorldEvent(world, C.Upgraded, () => One.Haptics.impact('rigid'))
  useWorldEvent(world, C.Pulsed, () => One.Haptics.impact('soft'))
  useWorldEvent(world, C.Leaked, () => One.Haptics.notification('warning'))
  useWorldEvent(world, C.Flooded, () => One.Haptics.impact('heavy'))
  useWorldEvent(world, C.WaveStarted, () => One.Haptics.impact('heavy'))
  useWorldEvent(world, C.Risen, () => One.Haptics.notification('warning'))
  useWorldEvent(world, C.Cleared, () => One.Haptics.notification('success'))
  const lastBurn = useRef(0)
  useWorldEvent(world, C.Killed, ({ kind, burned }) => {
    if (kind === 3) One.Haptics.impact('heavy')
    // a crowd burning away is one pulse, not a buzz
    else if (burned && world.time - lastBurn.current > 0.12) {
      lastBurn.current = world.time
      One.Haptics.impact('soft')
    }
  })
  useWorldEvent(world, C.Ended, ({ won }) =>
    One.Haptics.notification(won ? 'success' : 'error'),
  )

  function restart() {
    setSeed(seed + 1)
    setGame(createTidekeep({ level: Number(level), seed: seed + 1 }))
    setSpeed(1)
    setPaused(false)
  }

  function pause(next: boolean) {
    world.setPaused(next)
    setPaused(next)
  }

  return (
    <main className="screen">
      <Scene.View
        world={world}
        cameras={camera}
        quality={quality}
        style={{ position: 'absolute', inset: 0, width: '100%', height: '100%' }}
      />
      {over ? (
        <EndCard world={world} onRestart={restart} onLeave={() => router.back()} />
      ) : (
        <>
          <Banners key={seed} world={world} />
          <Status
            world={world}
            speed={speed}
            onSpeed={() => {
              const next = speed === 1 ? 2 : speed === 2 ? 3 : 1
              world.setSpeed(next)
              setSpeed(next)
            }}
            onPause={() => pause(true)}
          />
          <Controls world={world} />
          {paused && (
            <PauseCard
              onResume={() => pause(false)}
              onRestart={restart}
              onLeave={() => router.back()}
            />
          )}
        </>
      )}
    </main>
  )
}
