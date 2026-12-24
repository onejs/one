import {
  useLayoutEffect,
  useRef,
  useState,
  useSyncExternalStore,
  type ReactNode,
} from 'react'
import { NativeContainer } from '../ios/native-container'
import { NativeView } from '../native/view'
import { androidBackGuarded, subscribeAndroidBackGuard } from './navigation'
import { sheetRecord } from './presentation-records'

export function AndroidStackSheet({
  children,
  fraction,
  onDismiss,
}: {
  children: ReactNode
  fraction: number
  onDismiss(): void
}) {
  const controller = useRef<{ send(spec: object): void }>(null)
  const guarded = useSyncExternalStore(subscribeAndroidBackGuard, androidBackGuarded)
  const [frame, setFrame] = useState({ width: 0, height: 0 })
  useLayoutEffect(() => {
    controller.current?.send(sheetRecord({ open: true, fraction, guarded }))
  }, [fraction, guarded])
  return (
    <NativeContainer
      kind="androidSheet"
      controller={controller}
      style={{ position: 'absolute', inset: 0, pointerEvents: 'box-none' }}
      onEvent={({ event, payload }) => {
        if (event === 'dismiss') onDismiss()
        if (event === 'layout') {
          const { width, height } = payload
          if (typeof width === 'number' && typeof height === 'number')
            setFrame({ width, height })
        }
      }}
    >
      <NativeView style={frame}>{children}</NativeView>
    </NativeContainer>
  )
}
