import {
  useEffect,
  useEffectEvent,
  useImperativeHandle,
  useRef,
  type ReactElement,
} from 'react'
import { mountStage, type MountedStage } from './mountStage'
import type { StageProps } from './stageTypes'

export type { StageFit, StageHandle, StageProps } from './stageTypes'

export function Stage({
  worker,
  width,
  height,
  fit = 'contain',
  style,
  className,
  'aria-label': label,
  onError,
  ref,
}: StageProps): ReactElement {
  const frame = useRef<HTMLDivElement>(null)
  const running = useRef<MountedStage | undefined>(undefined)
  useImperativeHandle(
    ref,
    () => ({ post: (data, transfer) => running.current?.post(data, transfer) }),
    [],
  )
  const reportError = useEffectEvent((message: string) => {
    if (onError) onError(message)
    else console.error(message)
  })

  useEffect(() => {
    const box = frame.current
    if (!box) return
    const mounted = mountStage(box, { worker, width, height, fit, onError: reportError })
    running.current = mounted
    return () => {
      running.current = undefined
      mounted?.dispose()
    }
  }, [worker, width, height, fit])

  useEffect(() => {
    running.current?.setLabel(label)
  })

  return (
    <div
      ref={frame}
      className={className}
      style={{ display: 'grid', placeItems: 'center', overflow: 'hidden', ...style }}
    />
  )
}
