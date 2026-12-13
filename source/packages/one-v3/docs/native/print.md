---
title: Print
description: Present the system print sheet for a local PDF
---

`One.Print` shows the system print sheet for a PDF stored in the app's local
files. It does not create PDFs or download remote URLs: write the PDF with
[File System](file-system.md) or copy one in with the document picker
first.

On iOS it presents `UIPrintInteractionController`; on macOS it runs a
PDFKit print operation. On web `isAvailable()` resolves `false` and
`printPdf` rejects (`window.print` prints the current page, not a PDF).
On Android it opens the system print dialog through `PrintManager`, and
`completed` is `false` when the person backs out before the job reaches
the print spooler. Linux has no implementation: `One.Print` is missing
there.

## Usage

```tsx
import { One } from 'one'

async function printInvoice(fileUri: string) {
  if (await One.Print.isAvailable()) {
    const result = await One.Print.printPdf(fileUri, 'Invoice')
    if (result.completed) {
      console.log('print request completed')
    }
  }
}
```

The job name defaults to the PDF's filename without its extension. No
configuration is needed.

## How it works

`printPdf` needs a local `file://` URI pointing at an existing,
readable PDF with at least one page. Bad argument types and empty
strings throw before reaching native code; native failures carry one
code each for nonlocal URIs, missing files, invalid or empty PDFs,
unavailable printing, missing presenters, and system print errors.
One sheet runs at a time; a second request while one is open rejects
as busy.

Tapping the system Cancel button resolves `{ completed: false }`; a
completed system request resolves `{ completed: true }`. Completion
reports the sheet's request, not delivered paper. `isAvailable` reports
whether the system can present printing at all, even with no printer
selected.

## API reference

<PropsTable
  title="Methods"
  source="specs/OnePrint.nitro.ts#OnePrint"
  data={[
    {
      "name": "isAvailable",
      "type": "() => Promise<boolean>",
      "description": "Whether the system can present printing."
    },
    {
      "name": "printPdf",
      "type": "(fileUri: string, jobName?: string) => Promise<PrintResult>",
      "description": "Print a local PDF. Job name defaults to the filename."
    }
  ]}
/>

<PropsTable
  title="Result"
  source="specs/OnePrint.nitro.ts#PrintResult"
  data={[
    {
      "name": "completed",
      "type": "boolean",
      "description": "True when the system completed its request."
    }
  ]}
/>

## Platform differences

| | iOS | macOS | Web |
| --- | --- | --- | --- |
| Sheet | `UIPrintInteractionController` | PDFKit print panel | None |
| `isAvailable()` | When the device can print | Yes | `false` |

## Limits and gotchas

- **Local PDFs only.** Remote URLs must be downloaded to a file first;
  nonlocal URIs reject with `E_PRINT_URI`.
- **Completion is not delivery.** The result reports the sheet's
  request. Printers can still jam, empty, or go offline after it.
- **One sheet at a time.** A second `printPdf` while one is open
  rejects as busy. Await each sheet fully.
- **Empty PDFs reject.** The file must exist, read, and hold at least
  one page.
- **Prove jobs on hardware.** Simulators prove presentation and cancel;
  an actual printed page needs a printer and a device.

## Examples

### Print a downloaded invoice

```tsx
import { One } from 'one'

async function printFromUrl(url: string, jobName: string) {
  const bytes = await (await fetch(url)).arrayBuffer()
  const uri = `${One.FileSystem.getDirectories().cache}/invoice.pdf`
  await One.FileSystem.writeFile(uri, toBase64(bytes), 'base64')
  try {
    if (!(await One.Print.isAvailable())) return false
    const result = await One.Print.printPdf(uri, jobName)
    return result.completed
  } finally {
    await One.FileSystem.delete(uri)
  }
}

function toBase64(bytes: ArrayBuffer) {
  return btoa(String.fromCharCode(...new Uint8Array(bytes)))
}
```

The download is written to the cache directory as a file, which is what
`printPdf` needs, and deleted once the sheet closes.

### Offer printing only where it works

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function PrintButton({ fileUri }: { fileUri: string }) {
  const [available, setAvailable] = useState(false)

  useEffect(() => {
    One.Print.isAvailable().then(setAvailable)
  }, [])

  if (!available) return null

  async function print() {
    const result = await One.Print.printPdf(fileUri)
    console.log('completed:', result.completed)
  }

  return <button type="button" onClick={print}>Print</button>
}
```

The button only shows where printing works. The job name comes from the
filename.
