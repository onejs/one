import { NSBitmapImageRep, NSBitmapImageRep_PropertyKey } from 'one/macos/AppKit'
import {
  AVCaptureDevice,
  AVCaptureDeviceInput,
  AVCapturePhotoOutput,
  AVCapturePhotoSettings,
  AVCaptureSession,
  AVURLAsset,
  AVVideoCodecKey,
  AVVideoCodecType,
} from 'one/macos/AVFoundation'
import { CGSizeApplyAffineTransform } from 'one/macos/CoreGraphics'
import { Bundle, Data, FileManager, NSData, NSError } from 'one/macos/Foundation'
import { UTType } from 'one/macos/UniformTypeIdentifiers'
import {
  cachePickedFiles,
  createPickerCache,
  pickFiles,
  withMacPicker,
} from '../filePicker.macos'
import { callSDKMethodAsync } from '../sdk/wire'
import type { PickedFile } from '../filePicker.macos'
import type { ImagePickerNativeResult } from '../specs/OneImagePicker.nitro'
import type { ResolvedImagePickerOptions } from './options'
import type { ImagePickerAsset, ImagePickerPermissionResponse } from './types'
import type { AVAssetTrack } from 'one/macos/AVFoundation'

function cameraDevice() {
  return Bundle.main.object('NSCameraUsageDescription')
    ? AVCaptureDevice.defaultFor('video')
    : null
}

function cameraPermission(): ImagePickerPermissionResponse {
  const authorization = cameraDevice()
    ? AVCaptureDevice.authorizationStatus('video')
    : 'denied'
  const granted = authorization === 'authorized'
  const undetermined = authorization === 'notDetermined'
  return {
    status: granted ? 'granted' : undetermined ? 'undetermined' : 'denied',
    granted,
    canAskAgain: granted || undetermined,
  }
}

async function describe(file: PickedFile, quality: number): Promise<ImagePickerAsset> {
  const { uri, name, size, mimeType } = file
  const type = file.type ? UTType.initIdentifierAllowUndeclared(file.type, true) : null
  const result: ImagePickerAsset = {
    uri,
    fileName: name,
    fileSize: size,
    mimeType,
    type: 'image',
    width: 0,
    height: 0,
  }
  if (type?.conforms(UTType.movie)) {
    result.type = 'video'
    const asset = AVURLAsset.initUrl(uri)
    const seconds = asset.duration.seconds
    if (Number.isFinite(seconds)) result.duration = seconds * 1000
    const tracks = await new Promise<AVAssetTrack[] | null>((resolve) => {
      asset.loadTracksWithMediaTypeCompletionHandler('video', resolve)
    })
    const track = tracks?.[0]
    if (track) {
      const size = CGSizeApplyAffineTransform(track.naturalSize, track.preferredTransform)
      result.width = Math.abs(size.width)
      result.height = Math.abs(size.height)
    }
  } else {
    const image = NSBitmapImageRep.initData(Data.initContentsOfOptions(uri))
    if (image) {
      result.width = image.pixelsWide
      result.height = image.pixelsHigh
      if (quality < 1 && type?.identifier === UTType.jpeg.identifier) {
        const jpeg = image.representation(
          'jpeg',
          new Map([[NSBitmapImageRep_PropertyKey.compressionFactor, quality]]),
        )
        if (jpeg) {
          NSData.initData(jpeg).writeToOptions(uri, ['atomic'])
          result.fileSize = jpeg.byteLength
        }
      }
    }
  }
  return result
}

async function launchLibrary(
  options: ResolvedImagePickerOptions,
): Promise<ImagePickerNativeResult> {
  if (options.allowsEditing)
    throw new Error('ImagePicker.launchLibrary: cropping is unavailable on macOS')
  const uris = await pickFiles(
    options.mediaTypes.map((type) => (type === 'images' ? UTType.image : UTType.movie)),
    options.selectionLimit !== 1,
  )
  if (!uris?.length) return { canceled: true }
  const selected = options.selectionLimit ? uris.slice(0, options.selectionLimit) : uris
  const { folder, files } = cachePickedFiles(selected)
  try {
    const assets: ImagePickerAsset[] = []
    for (const file of files) assets.push(await describe(file, options.quality))
    return { canceled: false, assets }
  } catch (error) {
    FileManager.default.removeItemAt(folder)
    throw error
  }
}

function launchCamera(
  options: ResolvedImagePickerOptions,
): Promise<ImagePickerNativeResult> {
  return withMacPicker(async () => {
    if (options.allowsEditing || !options.mediaTypes.includes('images')) {
      throw new Error(
        'ImagePicker.launchCamera: the macOS camera only supports still photos',
      )
    }
    const device = cameraDevice()
    if (!device) throw new Error('ImagePicker.launchCamera: no camera is available')
    if (!cameraPermission().granted)
      throw new Error('ImagePicker.launchCamera: camera permission is required')

    const session = AVCaptureSession.init()
    const output = AVCapturePhotoOutput.init()
    const input = AVCaptureDeviceInput.init(device)
    if (!session.canAddInput(input) || !session.canAddOutput(output)) {
      throw new Error('ImagePicker.launchCamera: macOS could not configure photo capture')
    }
    session.addInput(input)
    session.addOutput(output)
    let data: ArrayBuffer
    try {
      await callSDKMethodAsync(session, 'startRunning')
      if (
        !session.isRunning ||
        !output.availablePhotoCodecTypes.includes(AVVideoCodecType.jpeg)
      ) {
        throw new Error('ImagePicker.launchCamera: macOS could not start JPEG capture')
      }
      data = await new Promise<ArrayBuffer>((resolve, reject) => {
        output.capturePhoto(
          AVCapturePhotoSettings.init({ [AVVideoCodecKey]: AVVideoCodecType.jpeg }),
          {
            photoOutputDidFinishProcessingPhotoError(_output, photo, error) {
              if (error)
                return reject(new Error(new NSError(error.$handle).localizedDescription))
              const bytes = photo.fileDataRepresentation()
              if (bytes) resolve(bytes)
              else
                reject(
                  new Error('ImagePicker.launchCamera: the camera returned no photo'),
                )
            },
            photoOutputDidFinishCaptureForError(_output, _settings, error) {
              if (error)
                reject(new Error(new NSError(error.$handle).localizedDescription))
            },
          },
        )
      })
    } finally {
      if (session.isRunning) await callSDKMethodAsync(session, 'stopRunning')
    }

    const folder = createPickerCache()
    const uri = folder.appendingPathComponent('photo.jpg')!
    try {
      NSData.initData(data).writeToOptions(uri, ['atomic'])
      const jpeg = UTType.jpeg
      const asset = await describe(
        {
          uri,
          name: 'photo.jpg',
          size: data.byteLength,
          type: jpeg.identifier,
          mimeType: jpeg.preferredMIMEType ?? undefined,
        },
        options.quality,
      )
      return { canceled: false, assets: [asset] }
    } catch (error) {
      FileManager.default.removeItemAt(folder.absoluteString!)
      throw error
    }
  })
}

const backend = {
  launchLibrary,
  launchCamera,
  async getCameraPermissions() {
    return cameraPermission()
  },
  async requestCameraPermissions() {
    if (cameraPermission().status === 'undetermined') {
      await new Promise((resolve) => AVCaptureDevice.requestAccess('video', resolve))
    }
    return cameraPermission()
  },
}

export function imagePickerNative() {
  return backend
}
