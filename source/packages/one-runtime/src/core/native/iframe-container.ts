import { ContainerKind, ContainerRecord } from '../../ios/container-record'
import type { NativeContainerSpec } from '../../web/coreContract'

const frameAttributes = ['src', 'srcdoc', 'sandbox', 'allow', 'referrerpolicy', 'name']
const htmlEntities: Record<string, string> = {
  '&': '&amp;',
  '"': '&quot;',
  '<': '&lt;',
  '>': '&gt;',
}

export function iframeContainer(
  attributes: ReadonlyMap<string, string>,
  onLoad: () => void,
): NativeContainerSpec {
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
  const html =
    '<!doctype html><meta charset="utf-8">' +
    '<style>iframe{position:fixed;inset:0;border:0;width:100%;height:100%}</style>' +
    `<iframe${frame}></iframe>`
  return {
    kind: 'iframe',
    payload: new ContainerRecord(ContainerKind.iframe)
      .string(html)
      .string(attributes.get('title') ?? '')
      .bytes(),
    onEvent: onLoad,
  }
}
