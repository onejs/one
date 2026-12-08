---
title: Data Scanner
description: Recognize live text and machine-readable codes with VisionKit
---

`iOS.DataScannerViewController` wraps VisionKit's live data scanner:
point the camera at text or barcodes and read what it recognizes as it
goes. Use it for coupon codes, serial numbers, business cards, and
tickets. To capture document pages as images, use the
[document camera](document-camera.md).

It needs an iOS build, supported hardware, and
`native.app.imagePicker.camera`, which becomes `NSCameraUsageDescription`.
Check `isSupported` and `isAvailable` before presenting; the simulator
reports unsupported.

## Usage

```tsx
import { iOS } from 'one/ios'

const Scanner = iOS.DataScannerViewController
if (Scanner.isSupported && Scanner.isAvailable) {
  const scanner = new Scanner({
    recognizedDataTypes: [Scanner.RecognizedDataType.text(), Scanner.RecognizedDataType.barcode()],
    recognizesMultipleItems: true,
  })
  scanner.delegate = {
    dataScanner: (sender, event) => {
      if ('didTapOn' in event) {
        sender.stopScanning()
        void sender.dismiss()
      }
    },
  }
  await scanner.present()
  scanner.startScanning()
  for await (const items of scanner.recognizedItems) {
    // each batch lists the items in reading order
    if (items.length > 0) break
  }
  scanner.stopScanning()
  await scanner.dismiss()
}
```

Scanning starts only when you call `startScanning` after presenting.
Batches arrive through `recognizedItems`; breaking the loop cancels the
subscription.

## How it works

The initializer takes Swift's labeled arguments as one object.
`recognizedDataTypes` is an array; VisionKit drops duplicates.
`RecognizedDataType.text(languages, textContentType?)` and
`RecognizedDataType.barcode(symbologies)` match the SDK factories.
Symbologies are Vision's raw values, such as `'VNBarcodeSymbologyQR'`.
Text content types are `'dateTimeDuration'`, `'emailAddress'`,
`'flightNumber'`, `'fullStreetAddress'`, `'shipmentTrackingNumber'`,
`'telephoneNumber'`, `'URL'`, and `'currency'`. Configuration is
read-only after initialization; every field except the data types is
optional and defaults as in VisionKit.

`recognizedItems` is an async iterable of item arrays from VisionKit's
async stream. Each iterator holds its own subscription: breaking a
`for await` loop cancels it, and if you call `next` yourself, call
`return` to cancel. Every batch is the complete, ordered list of items,
empty ones included. `stopScanning` pauses recognition but does not end
iteration.

The delegate's overloads become one `dataScanner(sender, event)` method
whose event is a tap, add, update, remove, or became-unavailable case.
Add, update, and remove events include every tracked item.
`dataScannerDidZoom` stays a separate method. The unavailable event says
whether the scanner is unsupported or the camera is restricted.

Recognized items have a `'text'` or `'barcode'` type, a UUID string id,
and bounds with four corner points. Text items carry a `transcript`;
barcodes carry an optional `payloadStringValue`. Vision's observation
objects and the overlay container view are not bound.

`present` shows the scanner from the app's current screen and `dismiss`
removes it; both resolve after the transition. Dismissing stops
scanning; delegate events never dismiss. `capturePhoto` returns the same
image object as the document camera, with PNG and JPEG output.
`regionOfInterest` is a rectangle in view points; `undefined` clears it.
Zoom factors use VisionKit's units.

## API reference

<PropsTable
  title="Availability"
  source="data-scanner/types.ts#DataScannerAvailability"
  data={[
    {
      "name": "isSupported",
      "type": "boolean",
      "description": "Static SDK hardware support."
    },
    {
      "name": "isAvailable",
      "type": "boolean",
      "description": "Static SDK camera availability."
    },
    {
      "name": "supportedTextRecognitionLanguages",
      "type": "string[]",
      "description": "Static SDK language identifiers."
    }
  ]}
/>

<PropsTable
  title="Initializer configuration"
  source="data-scanner/types.ts#DataScannerOptions"
  data={[
    {
      "name": "recognizedDataTypes",
      "required": true,
      "type": "DataScannerRecognizedDataType[]",
      "description": "Required text and barcode filters."
    },
    {
      "name": "qualityLevel",
      "type": "DataScannerQualityLevel",
      "description": "balanced by default; also fast or accurate."
    },
    {
      "name": "recognizesMultipleItems",
      "type": "boolean",
      "description": "Defaults to false."
    },
    {
      "name": "isHighFrameRateTrackingEnabled",
      "type": "boolean",
      "description": "Defaults to true."
    },
    {
      "name": "isPinchToZoomEnabled",
      "type": "boolean",
      "description": "Defaults to true."
    },
    {
      "name": "isGuidanceEnabled",
      "type": "boolean",
      "description": "Defaults to true."
    },
    {
      "name": "isHighlightingEnabled",
      "type": "boolean",
      "description": "Defaults to false."
    }
  ]}
/>


<PropsTable
  title="Controller"
  source="data-scanner/types.ts#DataScannerController"
  data={[
    {
      "name": "delegate",
      "type": "DataScannerViewControllerDelegate | null",
      "description": "Native scanner events; defaults to null."
    },
    {
      "name": "regionOfInterest",
      "type": "DataScannerRect | undefined",
      "description": "Scan region in view points."
    },
    {
      "name": "isScanning",
      "type": "boolean",
      "description": "Native scanning state."
    },
    {
      "name": "minZoomFactor",
      "type": "number",
      "description": "SDK minimum supported zoom."
    },
    {
      "name": "maxZoomFactor",
      "type": "number",
      "description": "SDK maximum supported zoom."
    },
    {
      "name": "zoomFactor",
      "type": "number",
      "description": "Current camera zoom."
    },
    {
      "name": "recognizedItems",
      "type": "AsyncIterable<RecognizedItem[]>",
      "description": "Native async stream of complete batches."
    },
    {
      "name": "present",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Presents the scanner; animation defaults to true."
    },
    {
      "name": "dismiss",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Stops scanning and dismisses; animation defaults to true."
    },
    {
      "name": "startScanning",
      "type": "() => void",
      "description": "Starts native recognition or throws."
    },
    {
      "name": "stopScanning",
      "type": "() => void",
      "description": "Stops recognition."
    },
    {
      "name": "capturePhoto",
      "type": "() => Promise<UIImage>",
      "description": "Captures a high-resolution native image."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Scanner | VisionKit live | Throws | Throws |
| Text | Live transcript | None | None |
| Codes | Live payloads | None | None |
| Support | Per device | Never | Never |

## Limits and gotchas

- **Start scanning yourself.** Presenting shows the viewfinder;
  recognition runs only after `startScanning`.
- **Cancel iteration you abandon.** Breaking `for await` cancels, but a
  manually advanced iterator needs `return` to release its subscription.
- **Dismissal is yours.** Delegate events never dismiss. Stop scanning
  and dismiss when the flow ends.
- **Batches can be empty.** An empty array is not an error; check for
  items before acting.
- **Test on a device.** The simulator reports unsupported; recognition,
  taps, zoom, and capture all need hardware.

## Examples

### Scan one QR code

```tsx
import { iOS } from 'one/ios'

async function scanQrCode(): Promise<string | null> {
  const Scanner = iOS.DataScannerViewController
  if (!Scanner.isSupported || !Scanner.isAvailable) return null
  const scanner = new Scanner({
    recognizedDataTypes: [Scanner.RecognizedDataType.barcode(['VNBarcodeSymbologyQR'])],
  })
  await scanner.present()
  scanner.startScanning()
  try {
    for await (const items of scanner.recognizedItems) {
      const code = items.find(
        (item) => item.type === 'barcode' && item.payloadStringValue
      )
      if (code?.payloadStringValue) return code.payloadStringValue
    }
  } finally {
    scanner.stopScanning()
    await scanner.dismiss()
  }
  return null
}
```

Limiting it to QR keeps other barcodes out. The first payload wins, and
`finally` stops and dismisses however the loop ends.

### Read a tracking number

```tsx
import { iOS } from 'one/ios'

async function readTrackingNumber(): Promise<string | null> {
  const Scanner = iOS.DataScannerViewController
  if (!Scanner.isSupported || !Scanner.isAvailable) return null
  const scanner = new Scanner({
    recognizedDataTypes: [
      Scanner.RecognizedDataType.text([], 'shipmentTrackingNumber'),
    ],
  })
  await scanner.present()
  scanner.startScanning()
  try {
    for await (const items of scanner.recognizedItems) {
      const line = items.find((item) => item.type === 'text' && item.transcript)
      if (line?.transcript) return line.transcript
    }
  } finally {
    scanner.stopScanning()
    await scanner.dismiss()
  }
  return null
}
```

The content type limits recognition to text shaped like a tracking
number, so surrounding print is ignored. Each item's transcript is
complete.
