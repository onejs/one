import { useEffect, useRef, useState, useSyncExternalStore } from 'react'
import { callAndroidService } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import { Portal, PortalHost } from '../OverlayPortal.native'
import { DomView } from '../web/DomView'
import type { PictureInPictureProps } from './pictureInPictureTypes'

export type { PictureInPictureProps } from './pictureInPictureTypes'

// android's picture in picture shows the whole activity, so while it is up
// the children move into a full-window host above the app; the host mounts
// once a PictureInPicture does, and costs nothing before that.
const hostName = 'one-picture-in-picture'
const fill = { position: 'absolute', top: 0, right: 0, bottom: 0, left: 0 } as const
let mounted = 0
const hostListeners = new Set<() => void>()

function subscribeHost(listener: () => void) {
  hostListeners.add(listener)
  return () => {
    hostListeners.delete(listener)
  }
}

function retainHost() {
  if (++mounted === 1) for (const listener of hostListeners) listener()
}

function releaseHost() {
  if (--mounted === 0) for (const listener of hostListeners) listener()
}

export function PictureInPictureHost() {
  const shown = useSyncExternalStore(subscribeHost, () => mounted > 0)
  return shown ? <PortalHost name={hostName} style={fill} /> : null
}

function report(error: unknown) {
  console.error(error)
}

export function PictureInPicture({
  active = false,
  autoEnter = false,
  onActiveChange,
  children,
  ...props
}: PictureInPictureProps) {
  const [inWindow, setInWindow] = useState(false)
  const [size, setSize] = useState({ width: 0, height: 0 })
  const onChange = useRef(onActiveChange)
  useEffect(() => {
    onChange.current = onActiveChange
  }, [onActiveChange])

  useEffect(() => {
    retainHost()
    const stop = listenToDeviceService(
      'PictureInPicture',
      (event): event is boolean => typeof event === 'boolean',
      (next) => {
        setInWindow(next)
        onChange.current?.(next)
      },
    )
    return () => {
      stop()
      releaseHost()
    }
  }, [])

  useEffect(() => {
    callAndroidService('PictureInPicture', 'configure', { autoEnter, ...size }).catch(
      report,
    )
  }, [autoEnter, size])

  useEffect(() => {
    callAndroidService('PictureInPicture', 'setActive', { active }).catch(report)
  }, [active])

  return (
    <DomView
      {...props}
      onLayout={({ nativeEvent: { layout } }) =>
        setSize({ width: layout.width, height: layout.height })
      }
    >
      {/* one portal either way, so the children keep their state across the move */}
      <Portal hostName={inWindow ? hostName : undefined} style={{ flex: 1 }}>
        {children}
      </Portal>
    </DomView>
  )
}
