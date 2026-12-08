import { frameworkFile } from './frameworkFiles'
import type {
  NativeSourceMethod,
  NativeSourceStruct,
  NativeSourceView,
} from './nativeSourceContract'

export const nativeSourcePlatform = frameworkFile('packages/one-v3/src/platform')

export function toNativeSourceStructs(structs: NativeSourceStruct[]) {
  return Object.fromEntries(
    structs.map(({ name, fields }) => [
      name,
      { fields: fields.map(({ name, optional, wire }) => ({ name, optional, wire })) },
    ]),
  )
}

export function methodWired(method: NativeSourceMethod): boolean {
  return method.parameters.some((param) => param.wire) || method.resultWire !== undefined
}

export function methodSubscribed(method: NativeSourceMethod): boolean {
  return method.subscription !== undefined
}

export function renderMethodCall(
  target: string,
  method: NativeSourceMethod,
  hash: string,
): string {
  if (method.subscription) {
    const payloadWires = JSON.stringify(
      method.subscription.payload.map((arg) => arg.wire ?? null),
    )
    return `${method.name}: (listener) => subscribeNativeSourceEvent(${JSON.stringify(target)}, ${JSON.stringify(method.name)}, listener, ${JSON.stringify(hash)}, ${payloadWires}, nativeSourceStructs)`
  }
  if (!methodWired(method)) {
    return `${method.name}: (...args) => callNativeSource(${JSON.stringify(target)}, ${JSON.stringify(method.name)}, args, ${JSON.stringify(hash)})`
  }
  const paramWires = JSON.stringify(method.parameters.map((param) => param.wire ?? null))
  const resultWire = JSON.stringify(method.resultWire ?? null)
  return `${method.name}: (...args) => callNativeSource(${JSON.stringify(target)}, ${JSON.stringify(method.name)}, encodeNativeSourceArgs(args, ${paramWires}, nativeSourceStructs), ${JSON.stringify(hash)}).then((value) => decodeNativeSourceResult(value, ${resultWire}, nativeSourceStructs))`
}

export function renderViewWires(
  view: NativeSourceView,
  structs: NativeSourceStruct[],
): string {
  const props: Record<string, unknown> = {}
  const callbacks: Record<string, unknown> = {}
  for (const prop of view.props) {
    if (prop.wire) props[prop.name] = prop.wire
    if (prop.callback && prop.callback.some((arg) => arg.wire)) {
      callbacks[prop.name] = prop.callback.map((arg) => arg.wire ?? null)
    }
  }
  if (Object.keys(props).length === 0 && Object.keys(callbacks).length === 0) return ''
  return `, wires: ${JSON.stringify({ props, callbacks, structs: toNativeSourceStructs(structs) })}`
}
