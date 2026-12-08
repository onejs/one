import { videoRecord } from '@one/runtime/android/media-records'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { useLayoutEffect, useRef } from 'react'
import type { VideoPlayerProps } from './generated/controlTypes'

export function VideoPlayer({
  url = '',
  autoplay = false,
  contentFit = 'native',
  command = '',
  commandRevision = 0,
  seekToMs = 0,
  onVideoReady,
  onVideoError,
  onFirstFrame,
  onPlaybackStatus,
  swiftStyle: _swiftStyle,
  ...viewProps
}: VideoPlayerProps) {
  if (typeof url !== 'string' || !url)
    throw new Error('VideoPlayer url must be a non-empty string')
  if (!['native', 'contain', 'cover'].includes(contentFit))
    throw new Error('Unknown VideoPlayer contentFit: ' + contentFit)
  if (!['', 'play', 'pause', 'seek'].includes(command))
    throw new Error('Unknown VideoPlayer command: ' + command)
  if (!Number.isSafeInteger(commandRevision) || commandRevision < 0)
    throw new Error('VideoPlayer commandRevision must be a nonnegative safe integer')
  if (command && commandRevision === 0)
    throw new Error('VideoPlayer command requires a positive commandRevision')
  if (!command && commandRevision > 0)
    throw new Error('VideoPlayer commandRevision requires a command')
  if (!Number.isFinite(seekToMs) || seekToMs < 0)
    throw new Error('VideoPlayer seekToMs must be a nonnegative finite number')

  const controller = useRef<{ send(spec: object): void }>(null)
  useLayoutEffect(() => {
    controller.current?.send(
      videoRecord({
        url,
        autoplay,
        contentFit,
        command,
        commandRevision,
        seekToMs,
      }),
    )
  }, [url, autoplay, contentFit, command, commandRevision, seekToMs])

  return (
    <NativeContainer
      {...viewProps}
      kind="androidVideo"
      controller={controller}
      onEvent={({ event, payload }) => {
        switch (event) {
          case 'onNativeVideoPlayerVideoReady':
            if (typeof payload.width === 'number' && typeof payload.height === 'number')
              onVideoReady?.(payload.width, payload.height)
            break
          case 'onNativeVideoPlayerVideoError':
            if (typeof payload.message === 'string') onVideoError?.(payload.message)
            break
          case 'onNativeVideoPlayerFirstFrame':
            onFirstFrame?.()
            break
          case 'onNativeVideoPlayerPlaybackStatus':
            if (
              typeof payload.state === 'string' &&
              typeof payload.positionMs === 'number' &&
              typeof payload.durationMs === 'number'
            )
              onPlaybackStatus?.(payload.state, payload.positionMs, payload.durationMs)
            break
        }
      }}
    />
  )
}
