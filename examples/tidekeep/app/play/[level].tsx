import { useParams, useRouter } from 'one'
import { Scene, useResource, useWorldEvent } from 'one/game'
import { useEffect, useMemo, useRef, useState } from 'react'
import { Banners, Controls, EndCard, PauseCard, Status } from '../../components/Hud'
import * as C from '../../game/components'
import { levels } from '../../game/levels'
import { applySound, haptics, useSettings } from '../../game/settings'
import { createTidekeep } from '../../game/tidekeep'

// a slow graphics card gets a softer picture instead of a slow night
const dynamicScale = { min: 0.4, frameMs: 17 }

export function generateStaticParams() {
  return levels.map(({ id }) => ({ level: id }))
}

export default function Play() {
  const { level = '1' } = useParams<{ level: string }>()
  const router = useRouter()
  const [seed, setSeed] = useState(7)
  const [game, setGame] = useState(() => createTidekeep({ level: Number(level), seed }))
  const { world, camera } = game
  const { graphics } = useSettings()
  const quality = useMemo(
    () => ({ ...Scene.quality[graphics], dynamicScale }),
    [graphics],
  )
  useEffect(() => applySound(world), [world])
  const over = useResource(world, C.Over)
  const [speed, setSpeed] = useState(1)
  const [paused, setPaused] = useState(false)

  useWorldEvent(world, C.Built, () => haptics.impact('medium'))
  useWorldEvent(world, C.Rejected, () => haptics.notification('error'))
  useWorldEvent(world, C.Focused, () => haptics.selection())
  useWorldEvent(world, C.Upgraded, () => haptics.impact('rigid'))
  useWorldEvent(world, C.Pulsed, () => haptics.impact('soft'))
  useWorldEvent(world, C.Leaked, () => haptics.notification('warning'))
  useWorldEvent(world, C.Flooded, () => haptics.impact('heavy'))
  useWorldEvent(world, C.WaveStarted, () => haptics.impact('heavy'))
  useWorldEvent(world, C.Risen, () => haptics.notification('warning'))
  useWorldEvent(world, C.Cleared, () => haptics.notification('success'))
  const lastBurn = useRef(0)
  useWorldEvent(world, C.Killed, ({ kind, burned }) => {
    if (kind === 3) haptics.impact('heavy')
    // a crowd burning away is one pulse, not a buzz
    else if (burned && world.time - lastBurn.current > 0.12) {
      lastBurn.current = world.time
      haptics.impact('soft')
    }
  })
  useWorldEvent(world, C.Ended, ({ won }) =>
    haptics.notification(won ? 'success' : 'error'),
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
