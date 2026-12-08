import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainerHost } from '@one/runtime/ios/native-container'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import {
  forwardRef,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  type ComponentProps,
} from 'react'
import type { NativeContainer as ReactNativeContainer } from '../react-native/native-container'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type Camera from 'one/src/platform/specs/OneNativeCameraNativeComponent'
import type PictureInPicture from 'one/src/platform/specs/OneNativePictureInPictureNativeComponent'

const NativeContainer: typeof ReactNativeContainer = NativeContainerHost

type Controller = { send(spec: ContainerRecord): void }
type Payload = Record<string, unknown>
type Events<Props, Names extends keyof Props> = Omit<Props, Names> & {
  [Name in Names]?: (event: { nativeEvent: Payload }) => void
}

type PictureProps = Events<
  ComponentProps<typeof PictureInPicture>,
  'onNativePictureInPictureChange'
>
export const NativePictureInPicture = forwardRef<PeachInstance, PictureProps>(
  function NativePictureInPicture(
    { active, autoEnter, children, onNativePictureInPictureChange, ...viewProps },
    ref,
  ) {
    const controller = useRef<Controller>(null)
    // media_record.h PictureInPicture
    useLayoutEffect(() =>
      controller.current!.send(
        new ContainerRecord(ContainerKind.pictureInPicture).flag(active).flag(autoEnter),
      ),
    )
    return (
      <NativeContainer
        {...viewProps}
        kind="pictureInPicture"
        controller={controller}
        ref={ref}
        onEvent={({ payload }) =>
          onNativePictureInPictureChange?.({ nativeEvent: payload })
        }
      >
        {children}
      </NativeContainer>
    )
  },
)

type CameraEvent =
  | 'onNativeCameraState'
  | 'onNativeCameraCode'
  | 'onNativeCameraPicture'
  | 'onNativeCameraRecording'
type CameraProps = Events<ComponentProps<typeof Camera>, CameraEvent>
export const NativeCamera = forwardRef<PeachInstance, CameraProps>(function NativeCamera(
  {
    active,
    facing,
    codeTypes,
    flash,
    enableTorch,
    zoom,
    zoomValue,
    fps,
    hdr,
    stabilization,
    frameChannel,
    onNativeCameraState,
    onNativeCameraCode,
    onNativeCameraPicture,
    onNativeCameraRecording,
    ...viewProps
  },
  ref,
) {
  const instance = useRef<PeachInstance>(null)
  const controller = useRef<Controller>(null)
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    const node = instance.current!.node
    return registerCommands(node, {
      takePicture(requestId, quality, base64) {
        __peachCall(
          'containerCommand',
          node,
          'takePicture',
          JSON.stringify({ requestId, quality, base64 }),
        )
      },
      startRecording(requestId, audio) {
        __peachCall(
          'containerCommand',
          node,
          'startRecording',
          JSON.stringify({ requestId, audio }),
        )
      },
      stopRecording(requestId) {
        __peachCall(
          'containerCommand',
          node,
          'stopRecording',
          JSON.stringify({ requestId }),
        )
      },
    })
  }, [])
  // media_record.h Camera
  useLayoutEffect(() => {
    const out = new ContainerRecord(ContainerKind.camera)
      .optionalFlag(active)
      .string(facing)
      .count(codeTypes?.length ?? 0)
    for (const type of codeTypes ?? []) out.string(type)
    controller.current!.send(
      out
        .string(flash)
        .flag(enableTorch)
        .optionalNumber(zoom)
        .string(zoomValue)
        .optionalNumber(fps)
        .flag(hdr)
        .string(stabilization)
        .optionalNumber(frameChannel),
    )
  })
  const handlers = {
    onNativeCameraState,
    onNativeCameraCode,
    onNativeCameraPicture,
    onNativeCameraRecording,
  }
  return (
    <NativeContainer
      {...viewProps}
      kind="camera"
      controller={controller}
      ref={instance}
      onEvent={({ event, payload }) => {
        if (
          event === 'onNativeCameraState' ||
          event === 'onNativeCameraCode' ||
          event === 'onNativeCameraPicture' ||
          event === 'onNativeCameraRecording'
        )
          handlers[event]?.({ nativeEvent: payload })
      }}
    />
  )
})
