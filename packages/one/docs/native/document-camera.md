---
title: Document Camera
description: Scan multipage documents with the iOS system camera
---

`iOS.VNDocumentCameraViewController` presents VisionKit's document
camera, with its multipage capture, crop, and review screens. Use it to
scan receipts, contracts, and whiteboards. For live text and barcode
recognition in the viewfinder, use the [data scanner](data-scanner.md).

It needs an iOS build, a supported device, and
`native.app.imagePicker.camera`, which becomes `NSCameraUsageDescription`.
`isSupported` checks the hardware, not camera permission. Simulators
cannot scan documents.

## Usage

```tsx
import { iOS } from 'one/ios'

if (iOS.VNDocumentCameraViewController.isSupported) {
  const camera = new iOS.VNDocumentCameraViewController()
  camera.delegate = {
    documentCameraViewController: async (controller, result) => {
      try {
        if ('didFinishWith' in result) {
          const scan = result.didFinishWith
          for (let at = 0; at < scan.pageCount; at++) {
            const image = scan.imageOfPage(at)
            const bytes = image.pngData()
            // upload or save the page bytes here
          }
        } else {
          const error = result.didFailWith
          console.error(error.domain, error.code, error.localizedDescription)
        }
      } finally {
        await controller.dismiss()
      }
    },
    documentCameraViewControllerDidCancel: (controller) => {
      void controller.dismiss()
    },
  }
  await camera.present()
}
```

The delegate owns dismissal, as in VisionKit. Completion delivers the
scan or the failure; cancelling calls its own method instead.

## How it works

Keep a reference to the controller while it is in use; each has its own
delegate and presentation state. Presenting a controller that is already
presented, or mid-transition, rejects. `present` also rejects, before any
delegate call, on unsupported hardware, without a camera usage
description, or when there is no screen to present from. Failures passed
to the delegate keep the `NSError` domain, code, and localized
description.

The delegate's overloads become two methods:
`documentCameraViewController` receives `{ didFinishWith: scan }` or
`{ didFailWith: error }`, and `documentCameraViewControllerDidCancel`
receives the controller. `present` and `dismiss` show and remove
VisionKit's own camera from the app's current screen.

The scan has a `title`, a `pageCount`, and `imageOfPage(index)`, which
throws for an index that is not a whole number in range. A page image has
its point size, its scale, and `pngData()` and `jpegData(quality)`, which
return an `ArrayBuffer`, or undefined when UIKit cannot encode the image.
JPEG quality runs from 0 to 1. Pages are encoded only when you ask.

## API reference

<PropsTable
  title="Class availability"
  source="vision-kit/types.ts#VNDocumentCameraAvailability"
  data={[
    {
      "name": "isSupported",
      "type": "boolean",
      "description": "Static SDK device support check. False on web; native getter requires an iOS build."
    }
  ]}
/>

<PropsTable
  title="Controller"
  source="vision-kit/types.ts#VNDocumentCameraViewControllerInstance"
  data={[
    {
      "name": "delegate",
      "type": "VNDocumentCameraViewControllerDelegate<VNDocumentCameraViewControllerInstance> | null",
      "description": "Receives completion, cancellation or failure. Defaults to null."
    },
    {
      "name": "present",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Presents from the current app controller. Resolves after presentation; animated defaults to true."
    },
    {
      "name": "dismiss",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Dismisses the camera. Resolves after dismissal; animated defaults to true."
    }
  ]}
/>

<PropsTable
  title="Scan"
  source="specs/OneDocumentCamera.nitro.ts#DocumentCameraScan"
  data={[
    {
      "name": "title",
      "type": "string",
      "description": "Native scan title."
    },
    {
      "name": "pageCount",
      "type": "number",
      "description": "Number of captured pages."
    },
    {
      "name": "imageOfPage",
      "type": "(at: number) => DocumentCameraImage",
      "description": "Native page image at a valid zero-based index."
    }
  ]}
/>

<PropsTable
  title="Page image"
  source="specs/OneDocumentCamera.nitro.ts#DocumentCameraImage"
  data={[
    {
      "name": "size",
      "type": "DocumentCameraImageSize",
      "description": "Width and height in points."
    },
    {
      "name": "scale",
      "type": "number",
      "description": "Pixels per point."
    },
    {
      "name": "pngData",
      "type": "() => ArrayBuffer | undefined",
      "description": "Encodes the page as PNG."
    },
    {
      "name": "jpegData",
      "type": "(compressionQuality: number) => ArrayBuffer | undefined",
      "description": "Encodes the page as JPEG."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Camera | VisionKit UI | Throws | Throws |
| Support | Per device | Never | Never |
| Pages | Native scan | None | None |

## Limits and gotchas

- **The delegate must dismiss.** Finish, failure, and cancel each need a
  dismiss call, or the camera stays on screen.
- **Support is not permission.** `isSupported` checks hardware only; the
  camera prompt still appears on first use.
- **Simulators cannot scan.** `isSupported` is false there. Test capture,
  crop, review, and cancel on a device.
- **One presentation per controller.** Presenting twice, or during a
  transition, rejects. Create a controller for each scan.
- **Encode pages promptly.** The scan holds native images; read the bytes
  you need in the completion callback rather than keeping the scan.

## Examples

### Scan receipts to JPEG bytes

```tsx
import { iOS } from 'one/ios'

async function scanReceipts(): Promise<ArrayBuffer[]> {
  if (!iOS.VNDocumentCameraViewController.isSupported) return []
  const camera = new iOS.VNDocumentCameraViewController()
  return new Promise((resolve, reject) => {
    camera.delegate = {
      documentCameraViewController: async (controller, result) => {
        try {
          if ('didFailWith' in result) {
            reject(new Error(result.didFailWith.localizedDescription))
            return
          }
          const scan = result.didFinishWith
          const pages: ArrayBuffer[] = []
          for (let at = 0; at < scan.pageCount; at++) {
            const bytes = scan.imageOfPage(at).jpegData(0.85)
            if (bytes) pages.push(bytes)
          }
          resolve(pages)
        } finally {
          await controller.dismiss()
        }
      },
      documentCameraViewControllerDidCancel: (controller) => {
        void controller.dismiss().then(() => resolve([]))
      },
    }
    void camera.present()
  })
}
```

The promise bridges the delegate into async flow: JPEG bytes on finish,
an empty list on cancel, a throw on failure. The dismiss in `finally`
covers every path.

### Count pages without keeping bytes

```tsx
import { iOS } from 'one/ios'

async function countPages(): Promise<number> {
  if (!iOS.VNDocumentCameraViewController.isSupported) return 0
  const camera = new iOS.VNDocumentCameraViewController()
  return new Promise((resolve) => {
    camera.delegate = {
      documentCameraViewController: async (controller, result) => {
        try {
          resolve('didFinishWith' in result ? result.didFinishWith.pageCount : 0)
        } finally {
          await controller.dismiss()
        }
      },
      documentCameraViewControllerDidCancel: (controller) => {
        void controller.dismiss().then(() => resolve(0))
      },
    }
    void camera.present()
  })
}
```

Page counts read straight off the scan without encoding a single image,
which keeps a counting flow light on memory.
