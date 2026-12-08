import { videoRecord } from '@one/runtime/android/media-records'
import { forwardRef, useLayoutEffect, useRef, type ComponentProps } from 'react'
import { NativeContainer } from '../react-native/native-container'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type VideoPlayer from 'one/src/platform/specs/OneNativeVideoPlayerNativeComponent'

type Events = Pick<
  ComponentProps<typeof VideoPlayer>,
  | 'onNativeVideoPlayerVideoReady'
  | 'onNativeVideoPlayerVideoError'
  | 'onNativeVideoPlayerFirstFrame'
  | 'onNativeVideoPlayerPlaybackStatus'
>
type Props = Omit<ComponentProps<typeof VideoPlayer>, keyof Events> & {
  [Name in keyof Events]?: (event: { nativeEvent: Record<string, unknown> }) => void
}

export const AndroidVideoPlayer = forwardRef<PeachInstance, Props>(
  function AndroidVideoPlayer(
    {
      url,
      autoplay,
      contentFit,
      command,
      commandRevision,
      seekToMs,
      swiftStyle: _swiftStyle,
      onNativeSDKEvent: _onNativeSDKEvent,
      onNativeVideoPlayerVideoReady,
      onNativeVideoPlayerVideoError,
      onNativeVideoPlayerFirstFrame,
      onNativeVideoPlayerPlaybackStatus,
      ...viewProps
    },
    ref,
  ) {
    const controller = useRef<{ send(spec: object): void }>(null)
    useLayoutEffect(() => {
      controller.current!.send(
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
    const handlers = {
      onNativeVideoPlayerVideoReady,
      onNativeVideoPlayerVideoError,
      onNativeVideoPlayerFirstFrame,
      onNativeVideoPlayerPlaybackStatus,
    }
    return (
      <NativeContainer
        {...viewProps}
        ref={ref}
        kind="androidVideo"
        controller={controller}
        onEvent={({ event, payload }) => {
          switch (event) {
            case 'onNativeVideoPlayerVideoReady':
            case 'onNativeVideoPlayerVideoError':
            case 'onNativeVideoPlayerFirstFrame':
            case 'onNativeVideoPlayerPlaybackStatus':
              handlers[event]?.({ nativeEvent: payload })
          }
        }}
      />
    )
  },
)
