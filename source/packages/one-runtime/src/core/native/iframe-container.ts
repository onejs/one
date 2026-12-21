import { webViewEvents, webViewRecord } from '../../android/media-records'
import { ContainerKind, ContainerRecord } from '../../ios/container-record'
import type { NativeContainerSpec } from '../../web/coreContract'

const frameAttributes = ['src', 'srcdoc', 'sandbox', 'allow', 'referrerpolicy', 'name']
const htmlEntities: Record<string, string> = {
  '&': '&amp;',
  '"': '&quot;',
  '<': '&lt;',
  '>': '&gt;',
}

function frameDocument(attributes: ReadonlyMap<string, string>) {
  const frame = frameAttributes
    .flatMap((name) => {
      const value = attributes.get(name)
      return value === undefined
        ? []
        : [
            ` ${name}="${value.replace(/[&"<>]/g, (character) => htmlEntities[character]!)}"`,
          ]
    })
    .join('')
  return (
    '<!doctype html><meta charset="utf-8">' +
    '<style>iframe{position:fixed;inset:0;border:0;width:100%;height:100%}</style>' +
    `<iframe${frame}></iframe>`
  )
}

export function iframeContainer(
  attributes: ReadonlyMap<string, string>,
  onLoad: () => void,
): NativeContainerSpec {
  return {
    kind: 'iframe',
    payload: new ContainerRecord(ContainerKind.iframe)
      .string(frameDocument(attributes))
      .string(attributes.get('title') ?? '')
      .bytes(),
    onEvent: onLoad,
  }
}

// android frames the document in its own web view host
export function androidIFrameContainer(
  attributes: ReadonlyMap<string, string>,
  onLoad: () => void,
): NativeContainerSpec {
  return {
    kind: 'androidWebView',
    payload: webViewRecord(
      { source: { html: frameDocument(attributes) }, setBuiltInZoomControls: false },
      1 << webViewEvents.indexOf('onLoadingFinish'),
    ).bytes(),
    onEvent: ({ event }) => {
      if (event === 'onLoadingFinish') onLoad()
    },
  }
}
