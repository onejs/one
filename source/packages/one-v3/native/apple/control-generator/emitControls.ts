import { deriveLeafSwift } from './derive'
import {
  collectValues,
  fieldsTS,
  hasRecords,
  recordTS,
  valueKey,
  valueTypesTS,
} from './emitValues'
import type { StyleField } from './catalog'
import type {
  Control,
  ControlAction,
  ControlField,
  ControlValue,
  ScalarType,
  ActionPayloadType,
} from './controlTypes'
import type { DerivedModifier, EventValueSchema } from './deriveSDK'
import type { Declaration } from './inventory'

const swiftScalar = (type: ActionPayloadType) =>
  ({ string: 'String', boolean: 'Bool', Double: 'Double', jsonStrings: 'String' })[type]
const tsScalar = (type: ActionPayloadType) =>
  ({
    string: 'string',
    boolean: 'boolean',
    Double: 'number',
    jsonStrings: 'readonly string[]',
  })[type]
const payloadOf = (field: ControlField) => {
  if (!field.payload) throw new Error('an objects field needs a payload shape')
  return field.payload
}
const swiftType = (field: ControlField) =>
  field.type === 'objects'
    ? `[OneNative${payloadOf(field).name}]`
    : field.type === 'strings'
      ? '[String]'
      : field.type === 'color'
        ? 'UIColor?'
        : swiftScalar(field.type)
const tsType = (field: ControlField) =>
  field.type === 'objects'
    ? `readonly ${payloadOf(field).name}[]`
    : field.type === 'strings'
      ? 'readonly string[]'
      : field.type === 'color'
        ? 'ColorValue'
        : tsScalar(field.type)
const nativeType = (field: ControlField) =>
  field.type === 'objects'
    ? `ReadonlyArray<${payloadOf(field).name}>`
    : field.type === 'strings'
      ? 'ReadonlyArray<string>'
      : field.type === 'color'
        ? 'ColorValue'
        : field.type
const literal = (value: string | boolean | number | readonly string[]) =>
  JSON.stringify(value)
const lower = (name: string) => name[0].toLowerCase() + name.slice(1)
const upper = (name: string) => name[0].toUpperCase() + name.slice(1)
// a sync value resolves its handle to a plain scalar before reaching native.
// nativeValue expressions name the public prop, so re-point them at the
// resolved binding on word boundaries.
const syncNativeValue = (value: ControlValue, synced: string) =>
  (value.nativeValue ?? value.prop).replace(
    new RegExp(`\\b${value.prop}\\b`, 'g'),
    synced,
  )
// an enum field defaulting to the empty string means unset; the Swift helper passes self through.
// a number a NativeState<number> handle may feed: continuous CGFloat or Double.
export const continuousNumber = (type: string, scalar?: { type: string }) =>
  ['CoreFoundation.CGFloat', 'Swift.Double'].includes(
    (scalar?.type ?? type).replace(/\?$/, ''),
  )
const optionalEnum = (field: ControlField) => Boolean(field.enum) && field.default === ''
// a style field that lists its values gets a named alias, so Swift.Glass can take the same
// names swiftStyle does. the spec keeps the plain string: React Native's codegen would turn
// a literal union into a C++ enum, and the Objective-C side reads a string.
const styleAlias = (field: StyleField) =>
  `${field.derived ? 'SDK' : ''}${upper(field.name)}`
const styleValuesName = (field: StyleField) =>
  field.derived ? `sdk${upper(field.name)}Values` : `${field.name}s`
const styleFieldType = (field: StyleField) =>
  field.publicType
    ? field.publicType
    : field.kind === 'number'
      ? 'number | NativeState<number>'
      : field.kind === 'boolean'
        ? 'boolean'
        : field.kind === 'color'
          ? 'ColorValue'
          : field.values
            ? styleAlias(field)
            : 'string'

export const eventValueType = (value: EventValueSchema): string => {
  if (value.kind === 'number') return 'number'
  if (value.kind === 'string') return 'string'
  if (value.kind === 'description') return 'string'
  if (value.kind === 'boolean') return 'boolean'
  if (value.kind === 'point') return '{ x: number; y: number }'
  if (value.kind === 'size') return '{ width: number; height: number }'
  if (value.kind === 'enum')
    return [...value.cases, ...(value.open ? ['unknown'] : [])]
      .map((item) => JSON.stringify(item))
      .join(' | ')
  if (value.kind === 'optional') return `${eventValueType(value.value)} | null`
  if (value.kind === 'array') return `readonly ${eventValueType(value.value)}[]`
  if (value.kind === 'verification')
    return '{ case: "verified"; jwsRepresentation: string; error: null } | { case: "unverified"; jwsRepresentation: string; error: string }'
  if (value.kind === 'result')
    return `{ case: "success"; value: ${eventValueType(value.value)} } | { case: "failure"; error: string }`
  if (value.kind === 'associatedEnum')
    return value.cases
      .map(
        (item) =>
          `{ case: ${JSON.stringify(item.name)}; values: readonly [${item.values.map(eventValueType).join(', ')}] }`,
      )
      .concat(value.open ? ['{ case: "unknown"; values: readonly [] }'] : [])
      .join(' | ')
  return `{ ${value.fields.map((field) => `${field.name}: ${eventValueType(field.value)}`).join('; ')} }`
}

export function emitControls(
  header: string,
  outputs: Map<string, string>,
  inventory: readonly Declaration[],
  styleFields: readonly StyleField[],
  derivedModifiers: readonly DerivedModifier[],
  controls: readonly Control[],
) {
  if (!controls.length) return
  // every Fabric host with a swiftStyle struct converts it through this one template, so a
  // new style field reaches handwritten hosts (Button, TabView) and generated ones alike.
  outputs.set(
    'ios/Generated/OneNativeStyleDictionary.h',
    header +
      `#pragma once
// C++ only: the Swift module umbrella imports every public header, so the guard keeps
// this template out of Swift's clang module.
#ifdef __cplusplus
#import <Foundation/Foundation.h>
#import <React/RCTConversions.h>

template <typename SwiftStyle>
static NSDictionary *OneNativeStyleDictionary(const SwiftStyle &swiftStyle) {
  NSMutableDictionary *style = [NSMutableDictionary new];
${styleFields
  .map((field) => {
    switch (field.kind) {
      case 'number':
        return `  if (swiftStyle.${field.name} >= 0) style[@"${field.name}"] = @(swiftStyle.${field.name});`
      case 'string':
        return `  if (!swiftStyle.${field.name}.empty()) style[@"${field.name}"] = RCTNSStringFromString(swiftStyle.${field.name});`
      case 'boolean':
        return `  if (swiftStyle.${field.name}) style[@"${field.name}"] = @YES;`
      case 'color':
        return `  if (swiftStyle.${field.name}) { UIColor *c = RCTUIColorFromSharedColor(swiftStyle.${field.name}); if (c) style[@"${field.name}"] = c; }`
    }
  })
  .join('\n')}
  if (!swiftStyle.sdkModifiers.empty()) style[@"sdkModifiers"] = RCTNSStringFromString(swiftStyle.sdkModifiers);
  return style;
}
#endif
`,
  )
  const hasSDKEvents = derivedModifiers.some(
    (modifier) =>
      modifier.kind.startsWith('event') ||
      modifier.kind.startsWith('binding') ||
      modifier.kind === 'sessionRequest' ||
      modifier.kind === 'pickerSelection' ||
      modifier.kind === 'transferSelection',
  )
  const publicStyleFields: readonly StyleField[] = [
    ...styleFields,
    ...derivedModifiers.map((modifier) => ({
      name: modifier.name,
      kind: 'string' as const,
      derived: true as const,
      publicType:
        modifier.kind === 'style' && modifier.factories?.length
          ? `SDK${upper(modifier.name)} | ${recordTS(modifier.cases!, modifier.factories, [])}`
          : hasRecords(modifier.value)
            ? `SDK${upper(modifier.name)} | SDK${valueKey(modifier.value!.type)}Record${modifier.kind === 'optionalEnum' ? ' | null' : ''}`
            : modifier.kind === 'event'
              ? '() => void'
              : modifier.kind === 'visualEffect'
                ? `Readonly<{ kind: ${modifier.cases!.map((item) => JSON.stringify(item.name)).join(' | ')}; value: number }>`
                : modifier.kind === 'optionSet'
                  ? `Readonly<{ ${modifier.arguments!.map((argument) => `${argument.field}?: ${argument.kind === 'number' ? 'number' : argument.kind === 'boolean' ? 'boolean' : 'string'}`).join('; ')} }>`
                  : modifier.kind === 'caseSet'
                    ? `readonly SDK${upper(modifier.name)}[]`
                    : modifier.kind === 'equatableKey'
                      ? 'string'
                      : modifier.kind === 'chartDescriptor'
                        ? 'Readonly<{ title?: string; summary?: string; xAxis: Readonly<{ title: string; range: readonly [number, number]; gridlinePositions?: readonly number[] }>; yAxis?: Readonly<{ title: string; range: readonly [number, number]; gridlinePositions?: readonly number[] }>; series: readonly Readonly<{ name: string; isContinuous: boolean; points: readonly Readonly<{ x: number; y?: number; label?: string }>[] }>[] }>'
                        : modifier.kind === 'phaseAnimation'
                          ? 'Readonly<{ effect: "opacity" | "scale" | "blur"; phases: readonly number[]; duration: number }>'
                          : modifier.kind === 'keyframeAnimation'
                            ? 'Readonly<{ effect: "opacity" | "scale" | "blur"; initialValue: number; frames: readonly Readonly<{ value: number; duration: number }>[]; repeating?: boolean }>'
                            : modifier.kind === 'seedKeyframeAnimation'
                              ? `Readonly<{ trigger: string; property: ${modifier.cases!.map((item) => JSON.stringify(item.name)).join(' | ')}; frames: readonly Readonly<{ value: number; duration: number }>[] }>`
                              : modifier.kind === 'registeredValue'
                                ? 'string'
                                : modifier.kind === 'selectionID'
                                  ? 'string'
                                  : modifier.kind === 'selectionIndex'
                                    ? 'number'
                                    : modifier.kind === 'eventAsync'
                                      ? '() => void | Promise<void>'
                                      : modifier.kind === 'eventAsyncStruct'
                                        ? modifier.arguments?.length
                                          ? `Readonly<{ ${modifier.arguments.map((argument) => `${argument.field}: ${argument.kind === 'stringArray' ? 'readonly string[]' : 'string'}`).join('; ')}; onAction: (value: ${eventValueType(modifier.eventValue!)}) => void | Promise<void> }>`
                                          : `(value: ${eventValueType(modifier.eventValue!)}) => void | Promise<void>`
                                        : modifier.kind === 'eventAsyncString'
                                          ? `Readonly<{ ${modifier.predicateLabel}: ${modifier.selectionMember ? 'string' : 'boolean'}; ${modifier.callbackLabel}: (value: ${eventValueType(modifier.eventValue!)}) => string | Promise<string> }>`
                                          : modifier.kind === 'sessionRequest'
                                            ? `Readonly<{ ${modifier.sessionRequest!.inputField}: string; onResult: (value: Readonly<{ ${modifier.sessionRequest!.outputFields.map((field) => `${field}: string`).join('; ')}; error: null }> | Readonly<{ ${modifier.sessionRequest!.outputFields.map((field) => `${field}: null`).join('; ')}; error: string }>) => void }>`
                                            : modifier.kind === 'pickerSelection'
                                              ? 'Readonly<{ isPresented: Readonly<{ value: boolean; onChange: (value: boolean) => void }>; title?: string; onSelection: (id: string) => void }>'
                                              : modifier.kind === 'transferSelection'
                                                ? `Readonly<{ isPresented: Readonly<{ value: boolean; onChange: (value: boolean) => void }>; onSelection: (url: string) => void; onError: (message: string) => void${modifier.transferSelection!.identifierField ? '; onItemIdentifier?: (id: string) => void' : ''} }>`
                                                : modifier.kind === 'eventBoolean'
                                                  ? '(value: boolean) => void'
                                                  : modifier.kind === 'eventNumber'
                                                    ? '(value: number) => void'
                                                    : modifier.kind === 'eventString'
                                                      ? '(value: string) => void'
                                                      : modifier.kind === 'eventEnum'
                                                        ? `(value: ${modifier.cases!.map((item) => JSON.stringify(item.name)).join(' | ')}) => void`
                                                        : modifier.kind ===
                                                            'eventEnumPair'
                                                          ? `(oldValue: ${modifier.cases!.map((item) => JSON.stringify(item.name)).join(' | ')}, newValue: ${modifier.cases!.map((item) => JSON.stringify(item.name)).join(' | ')}) => void`
                                                          : modifier.kind ===
                                                              'eventAssociatedEnum'
                                                            ? `(value: ${modifier.associatedCases!.map((item) => `{ case: ${JSON.stringify(item.name)}; values: readonly [${item.values.map(eventValueType).join(', ')}] }`).join(' | ')}) => void`
                                                            : modifier.kind ===
                                                                'eventStruct'
                                                              ? `(value: ${eventValueType(modifier.eventValue!)}) => void`
                                                              : modifier.kind ===
                                                                  'eventValueString'
                                                                ? 'Readonly<{ value: string; onChange: (value: string) => void }>'
                                                                : modifier.kind ===
                                                                    'eventReturnArray'
                                                                  ? 'Readonly<{ items: readonly string[]; onAction: () => void }>'
                                                                  : modifier.kind ===
                                                                      'eventDrop'
                                                                    ? `Readonly<{ of: readonly string[]; onDrop: (value: ${eventValueType(modifier.eventValue!)}) => void }>`
                                                                    : modifier.kind ===
                                                                        'eventNotification'
                                                                      ? 'Readonly<{ name: string; onAction: () => void }>'
                                                                      : modifier.kind ===
                                                                          'eventReturnEnum'
                                                                        ? `Readonly<{ result: ${modifier.cases!.map((item) => JSON.stringify(item.name)).join(' | ')}; onAction: (value: ${eventValueType(modifier.eventValue!)}) => void }>`
                                                                        : modifier.kind ===
                                                                              'bindingBoolean' ||
                                                                            modifier.kind ===
                                                                              'bindingFocusBoolean'
                                                                          ? 'Readonly<{ value: boolean; onChange: (value: boolean) => void }>'
                                                                          : modifier.kind ===
                                                                              'bindingString'
                                                                            ? 'Readonly<{ value: string; onChange: (value: string) => void }>'
                                                                            : modifier.kind ===
                                                                                'bindingOptionalString'
                                                                              ? 'Readonly<{ value: string | null; onChange: (value: string | null) => void }>'
                                                                              : modifier.kind ===
                                                                                  'bindingCodable'
                                                                                ? `Readonly<{ value: string${modifier.type.endsWith('?') ? ' | null' : ''}; onChange: (value: string) => void }>`
                                                                                : modifier.kind ===
                                                                                    'bindingPoint'
                                                                                  ? 'Readonly<{ value: Readonly<{ x: number; y: number }> | null; onChange: (value: Readonly<{ x: number; y: number }> | null) => void }>'
                                                                                  : modifier.kind ===
                                                                                      'bindingTextSelection'
                                                                                    ? 'Readonly<{ text: string; value: readonly (readonly [start: number, end: number])[] | null; onChange: (value: readonly (readonly [start: number, end: number])[] | null) => void }>'
                                                                                    : modifier.kind ===
                                                                                        'optionalBoolean'
                                                                                      ? 'boolean | null'
                                                                                      : modifier.kind ===
                                                                                          'optionalNumber'
                                                                                        ? continuousNumber(
                                                                                            modifier.type,
                                                                                            modifier.scalarConstructor,
                                                                                          )
                                                                                          ? 'number | NativeState<number> | null'
                                                                                          : 'number | null'
                                                                                        : modifier.kind ===
                                                                                              'number' &&
                                                                                            continuousNumber(
                                                                                              modifier.type,
                                                                                              modifier.scalarConstructor,
                                                                                            )
                                                                                          ? 'number | NativeState<number>'
                                                                                          : modifier.kind ===
                                                                                              'optionalString'
                                                                                            ? 'string | null'
                                                                                            : modifier.kind ===
                                                                                                'optionalURL'
                                                                                              ? 'string | null'
                                                                                              : modifier.kind ===
                                                                                                  'optionalEnum'
                                                                                                ? `SDK${upper(modifier.name)} | null`
                                                                                                : modifier.kind ===
                                                                                                    'gesture'
                                                                                                  ? modifier
                                                                                                      .gestureOptions!.map(
                                                                                                        (
                                                                                                          option,
                                                                                                        ) => {
                                                                                                          const callback = `${option.eventValue ? `(value: ${eventValueType(option.eventValue)})` : '()'} => void`
                                                                                                          // a drag may bind a native state and snap it; onEnded then reports the target.
                                                                                                          const binds =
                                                                                                            option.type ===
                                                                                                            'SwiftUI.DragGesture'
                                                                                                          return `Readonly<{ ${[
                                                                                                            `kind: ${JSON.stringify(option.name)}`,
                                                                                                            ...fieldsTS(
                                                                                                              option.options,
                                                                                                            ),
                                                                                                            ...(binds
                                                                                                              ? [
                                                                                                                  `bind?: Readonly<{ state: NativeState<number>; axis: 'x' | 'y'; range?: readonly [min: number, max: number] }>`,
                                                                                                                  'snap?: Readonly<{ targets: readonly number[]; animation: SDKAnimationValue }>',
                                                                                                                ]
                                                                                                              : []),
                                                                                                            ...(option.changed
                                                                                                              ? [
                                                                                                                  `onChanged?: ${callback}`,
                                                                                                                ]
                                                                                                              : []),
                                                                                                            `onEnded: ${binds ? `(value: ${eventValueType(option.eventValue!)} & Readonly<{ snapTarget?: number }>) => void` : callback}`,
                                                                                                          ].join(
                                                                                                            '; ',
                                                                                                          )} }>`
                                                                                                        },
                                                                                                      )
                                                                                                      .join(
                                                                                                        ' | ',
                                                                                                      )
                                                                                                  : modifier.kind ===
                                                                                                      'defaultFocusBoolean'
                                                                                                    ? 'boolean'
                                                                                                    : modifier.kind ===
                                                                                                        'dragContainer'
                                                                                                      ? 'boolean'
                                                                                                      : modifier.kind ===
                                                                                                          'dragSelection'
                                                                                                        ? 'readonly string[]'
                                                                                                        : modifier.kind ===
                                                                                                            'dragItemID'
                                                                                                          ? 'string'
                                                                                                          : modifier.kind ===
                                                                                                              'asyncObjectRequest'
                                                                                                            ? `Readonly<{ ${modifier.predicateLabel}: Readonly<{ value: boolean; onChange: (value: boolean) => void }>; latitude: number; longitude: number }>`
                                                                                                            : modifier.kind ===
                                                                                                                'record'
                                                                                                              ? `Readonly<{ ${modifier.arguments!.map((argument) => `${argument.field}: ${argument.kind === 'enum' ? `${argument.cases!.map((item) => JSON.stringify(item.name)).join(' | ')}${hasRecords(argument.value) ? ` | SDK${valueKey(argument.value!.type)}Record` : ''}` : argument.kind === 'number' ? (continuousNumber(argument.type, argument.scalarConstructor) ? 'number | NativeState<number>' : 'number') : argument.kind === 'boolean' ? 'boolean' : argument.kind === 'bindingBoolean' ? 'Readonly<{ value: boolean; onChange: (value: boolean) => void }>' : argument.kind === 'bindingOptionalURL' ? 'Readonly<{ value: string | null; onChange: (value: string | null) => void }>' : argument.kind === 'eventStruct' ? `(value: ${eventValueType(argument.eventValue!)}) => void` : argument.kind === 'classUpdate' || argument.kind === 'structUpdate' ? `Readonly<{ ${argument.fields!.map((field) => `${field.name}?: ${field.type === 'Swift.Bool' ? 'boolean' : field.type.endsWith('?') ? 'string | null' : 'string'}`).join('; ')} }>` : argument.kind === 'resultURL' || argument.kind === 'resultURLArray' ? `(result: Readonly<{ success: ${argument.kind === 'resultURL' ? 'string' : 'readonly string[]'} } | { failure: string }>) => void` : argument.kind === 'stringArray' || argument.kind === 'stringSet' ? 'readonly string[]' : argument.kind === 'numericStruct' || argument.kind === 'numericTuple' || argument.kind === 'numericRange' ? `Readonly<{ ${argument.fields!.map((field) => `${field.name}: number`).join('; ')} }>` : 'string'}${argument.optional ? ' | null' : ''}`).join('; ')} }>`
                                                                                                              : modifier.kind ===
                                                                                                                  'style'
                                                                                                                ? undefined
                                                                                                                : modifier.kind ===
                                                                                                                    'url'
                                                                                                                  ? 'string'
                                                                                                                  : modifier.kind ===
                                                                                                                      'string'
                                                                                                                    ? undefined
                                                                                                                    : modifier.kind,
      values: modifier.cases?.map((item) => item.name),
    })),
  ]
  const hasSync = controls.some((control) => control.value?.sync)
  const payloads: Record<string, NonNullable<ControlField['payload']>> = {}
  for (const control of controls)
    for (const field of Object.values(control.fields))
      if (field.type === 'objects') payloads[payloadOf(field).name] = payloadOf(field)
  // the public type may name a SwiftUI enum where the native prop carries a plain string.
  // the spec is read by React Native's codegen, which spells scalars its own way, so a
  // payload field is `number` in the public types and `Double` in the spec.
  const payloadType = (name: string, target: 'public' | 'spec') =>
    `Readonly<{ ${Object.entries(payloads[name].element)
      .map(
        ([key, type]) =>
          `${key}${payloads[name].optional?.includes(key) ? '?' : ''}: ${target === 'spec' ? type : payloads[name].publicTypes?.[key] || tsScalar(type)}`,
      )
      .join('; ')} }>`
  const runtimeStyleValueNames = new Set([
    'glassEffects',
    'glassEffectShapes',
    'materials',
    'sdkAnimationValues',
  ])
  let types =
    header +
    `import type { ColorValue, ViewProps } from 'react-native'
import type * as Styles from './swiftui'
import type { SFSymbolName } from './sfSymbolNames'
${[...new Set(controls.flatMap((control) => control.typeImports ?? []))].map((line) => `${line}\n`).join('')}import type { NativeState } from '../syncNativeState'


${publicStyleFields
  .filter((field) => field.values)
  .map((field) => {
    const valueName = styleValuesName(field)
    if (runtimeStyleValueNames.has(valueName)) {
      return `export const ${valueName} = [${field
        .values!.map((value) => JSON.stringify(value))
        .join(', ')}] as const
export type ${styleAlias(field)} = (typeof ${valueName})[number]`
    }
    return `export type ${styleAlias(field)} = ${field
      .values!.map((value) => JSON.stringify(value))
      .join(' | ')}`
  })
  .join('\n')}
${valueTypesTS(collectValues(derivedModifiers))}

export interface OneNativeStyle {
${publicStyleFields
  .map((field) => {
    const ios =
      derivedModifiers.find((modifier) => modifier.name === field.name)?.ios ?? 17
    return `${ios > 17 ? `  /** Needs iOS ${ios}. An older iOS leaves it out. */\n` : ''}  ${field.name}?: ${styleFieldType(field)}`
  })
  .join('\n')}
}

// the React Native props a One Native control honors. a composed control renders inside its
// parent's SwiftUI tree and its own UIView is never displayed, so the rest of ViewProps would
// be accepted and then silently do nothing.
//
// accessibility travels into the SwiftUI content, so it means the same thing in both
// positions. \`style\` and \`onLayout\` describe the outer Yoga box, which only a standalone
// control has: composed, a control is measured by its parent instead.
export type OneNativeViewProps = Pick<
  ViewProps,
  'accessibilityLabel' | 'accessibilityHint' | 'accessibilityValue' | 'testID' | 'style' | 'onLayout'
> & {
  swiftStyle?: OneNativeStyle
}
` +
    Object.keys(payloads)
      .map((name) => `export type ${name} = ${payloadType(name, 'public')}\n`)
      .join('')
  const controlBarrel: string[] = [header.trimEnd()]
  const schema = []
  // decorative controls delegate accessibility to SwiftUI; an accessible UIKit host
  // hides the content's image traits.
  for (const control of controls) {
    const { name, fields, value, actions = [] } = control
    const nativeName = 'OneNative' + name
    const slot = control.contentSlot
    const contentArguments = `model: model${slot ? `, ${slot.name}: ${slot.name}` : ''}`
    const fieldEntries = Object.entries(fields)
    // derived fields are native-only; object arrays travel through their own setter.
    const publicFields = fieldEntries.filter(([, field]) => !field.derived)
    // public-only fields have no native storage; native lists skip them.
    const nativeFields = fieldEntries.filter(([, field]) => !field.noNative)
    const plainFields = nativeFields.filter(
      ([, field]) => field.type !== 'objects' && field.type !== 'strings',
    )
    const objectFields = fieldEntries.filter(([, field]) => field.type === 'objects')
    // an omitted color arrives as the null shared color, which has no color to convert.
    const optionalSpec = new Set(
      fieldEntries.filter(([, field]) => field.type === 'color').map(([key]) => key),
    )
    // string arrays travel through their own setter like object arrays: the bridge diffs
    // before sending and the model owns the [String].
    const arrayFields = fieldEntries.filter(
      ([, field]) => field.type === 'objects' || field.type === 'strings',
    )
    const enumFields = publicFields.filter(([, field]) => field.enum)
    // a measured control reports the height SwiftUI measured, so it supplies its own shadow
    // node and the spec must not generate one. fill and presentation controls are sized by
    // React Native, so they keep the shadow node codegen writes.
    const measured = !control.layout
    const presentation = control.layout === 'presentation'
    const controlledPresentation = presentation && value?.type === 'boolean'
    const layer = control.standaloneLayer
    if (layer && (slot || measured || presentation || control.value || control.focus))
      throw new Error(
        `${name}: a standalone layer draws a fill-layout leaf without state`,
      )
    // weakSelf only exists for the blocks below it, so a control with none would declare it
    // and never read it.
    const callbacks =
      measured || !!value || actions.length > 0 || !!control.focus || hasSDKEvents
    for (const key of Object.keys(control.setBody ?? {}))
      if (fields[key]?.type !== 'strings')
        throw new Error(`OneNative ${name}: setBody names non-strings field ${key}`)
    // adopted leaves derive their body from the SDK signature; the hand-written body
    // stays as the byte-equality oracle until migration deletes it.
    let swiftBody = control.swift
    if (control.leaf) {
      const derived = deriveLeafSwift(
        inventory,
        control.leaf,
        enumFields.map(([key, field]) => ({ field: key, enum: field.enum! })),
      )
      if (derived !== control.swift)
        throw new Error(
          `OneNative ${name}: derived Swift differs from the hand-written body`,
        )
      swiftBody = derived
    }
    const publicValueType = value && (value.publicType ?? tsScalar(value.type))
    const objectName = (action: { event: string }) => `${name}${action.event}`
    const objectVariants = (action: ControlAction) => {
      const variants = action.object?.variants ?? []
      if (!action.object || !variants.length)
        throw new Error(`OneNative ${name}: object action needs at least one variant`)
      if (action.payload?.type !== 'string')
        throw new Error(
          `OneNative ${name}: object action payload needs a string type first`,
        )
      for (const variant of variants)
        for (const field of variant.fields)
          if (!(field in (action.payload ?? {})))
            throw new Error(
              `OneNative ${name}: object variant ${variant.type} names unknown payload field ${field}`,
            )
      return variants
    }
    const callbackType = (action: ControlAction) =>
      action.object
        ? `(${lower(action.event)}: ${objectName(action)}) => void`
        : `(${Object.entries(action.payload ?? {})
            .map(([key, type]) => `${key}: ${tsScalar(type)}`)
            .join(', ')}) => void`
    for (const action of actions.filter((action) => action.object)) {
      const variants = objectVariants(action)
      types += `export type ${objectName(action)} =\n${variants
        .map(
          (variant) =>
            `  | Readonly<{ type: '${variant.type}'${variant.fields
              .map((field) => `; ${field}: ${tsScalar(action.payload![field])}`)
              .join('')} }>`,
        )
        .join('\n')}\n`
    }
    types += `export interface ${name}Props extends OneNativeViewProps {
${
  value
    ? `  ${value.prop}: ${publicValueType}${value.sync ? ` | NativeState<${publicValueType}>` : ''}
  ${value.event}: (value: ${publicValueType}) => void
  revision?: number
`
    : ''
}${
      control.focus
        ? `  focused?: boolean
  onFocusChange?: (focused: boolean) => void
  focusRevision?: number
`
        : ''
    }${actions.map((action) => `  ${action.prop}?: ${callbackType(action)}\n`).join('')}${publicFields.map(([key, field]) => `  ${key}${(field.type === 'objects' && field.jsDefault === undefined) || field.required ? '' : '?'}: ${field.publicType ? `${field.publicType}${field.default === '' ? " | ''" : ''}` : field.enum ? `Styles.${field.enum}${optionalEnum(field) ? " | ''" : ''}` : tsType(field)}`).join('\n')}
}\n`
    const props = {
      ...(value
        ? {
            value: value.type,
            acknowledgedEvent: 'Int32',
            revision: 'Int32',
            ...(value.sync ? { syncStateId: 'Int32' } : {}),
          }
        : {}),
      ...(control.focus
        ? {
            focused: 'boolean',
            acknowledgedFocusEvent: 'Int32',
            focusRevision: 'Int32',
          }
        : {}),
      ...Object.fromEntries(nativeFields.map(([key, field]) => [key, nativeType(field)])),
    }
    const events: Record<string, Record<string, string>> = {
      ...(hasSDKEvents ? { onNativeSDKEvent: { name: 'string', value: 'string' } } : {}),
      ...(value
        ? {
            [`onNative${name}ValueChange`]: {
              value: value.type,
              eventCount: 'Int32',
              revision: 'Int32',
            },
          }
        : {}),
      ...(control.focus
        ? {
            [`onNative${name}FocusChange`]: {
              value: 'boolean',
              eventCount: 'Int32',
              revision: 'Int32',
            },
          }
        : {}),
      ...Object.fromEntries(
        actions.map((action) => [
          `onNative${name}${action.event}`,
          {
            ...Object.fromEntries(
              Object.entries(action.payload ?? {}).map(([key, type]) => [
                key,
                type === 'jsonStrings' ? 'string' : type,
              ]),
            ),
            eventCount: 'Int32',
          },
        ]),
      ),
    }
    schema.push({
      name: nativeName,
      publicName: name,
      props,
      events,
      enumProps: Object.fromEntries(
        fieldEntries.flatMap(([key, field]) => (field.enum ? [[key, field.enum]] : [])),
      ),
      controlled: value
        ? {
            value: 'value',
            event: `onNative${name}ValueChange`,
            ...(value.sync ? { sync: true as const } : {}),
          }
        : undefined,
      focus: control.focus
        ? { value: 'focused', event: `onNative${name}FocusChange` }
        : undefined,
      actions: actions.map((action) => ({
        publicProp: action.prop,
        event: `onNative${name}${action.event}`,
      })),
      layout: { kind: control.layout ?? 'measured' },
      slots: slot
        ? [
            {
              name: 'content',
              content: 'one-native',
              cardinality: 'many',
              layout: 'composed',
            },
          ]
        : [],
      interfaceOnly: measured,
    })
    const usedPayloads = [
      ...new Set(objectFields.map(([, field]) => payloadOf(field).name)),
    ]
    const codegenTypes = ['DirectEventHandler', 'Int32', 'Double', 'WithDefault'].filter(
      (type) => {
        if (type === 'DirectEventHandler') return Object.keys(events).length > 0
        if (type === 'Double' || type === 'WithDefault') return true
        return [
          ...Object.values(props),
          ...Object.values(events).flatMap((fields) => Object.values(fields)),
          ...usedPayloads.flatMap((payload) => Object.values(payloads[payload].element)),
        ].includes(type)
      },
    )
    outputs.set(
      `src/platform/specs/${nativeName}NativeComponent.ts`,
      header +
        `import type { ${[
          ...(/\bColorValue\b/.test(
            [
              ...Object.values(props),
              ...usedPayloads.map((payload) => payloadType(payload, 'spec')),
            ].join(' '),
          )
            ? ['ColorValue']
            : []),
          'ProcessedColorValue',
          'ViewProps',
        ].join(', ')} } from 'react-native'
${codegenTypes.length ? `import type { ${codegenTypes.join(', ')} } from 'react-native/Libraries/Types/CodegenTypes'` : ''}
import codegenNativeComponent from 'react-native/Libraries/Utilities/codegenNativeComponent'
${usedPayloads.map((payload) => `type ${payload} = ${payloadType(payload, 'spec')}`).join('\n')}
type OneNativeStyleNative = Readonly<{
${styleFields
  .map(
    (field) =>
      `  ${field.name}?: ${field.kind === 'number' ? 'WithDefault<Double, -1>' : field.kind === 'boolean' ? 'boolean' : field.kind === 'color' ? 'ProcessedColorValue' : 'string'}`,
  )
  .join('\n')}
  sdkModifiers?: string
}>
interface NativeProps extends ViewProps {
${Object.entries(props)
  .map(([key, type]) => `  ${key}${optionalSpec.has(key) ? '?' : ''}: ${type}`)
  .join('\n')}
  swiftStyle?: OneNativeStyleNative
${Object.entries(events)
  .map(
    ([key, fields]) =>
      `  ${key}?: DirectEventHandler<Readonly<{ ${Object.entries(fields)
        .map(([field, type]) => `${field}: ${type}`)
        .join('; ')} }>>`,
  )
  .join('\n')}
}
export default codegenNativeComponent<NativeProps>('${nativeName}'${measured ? ', { interfaceOnly: true }' : ''})
`,
    )
    const parameters = [
      ...(value ? [value.prop, value.event, 'revision = 0'] : []),
      ...(control.focus ? ['focused', 'onFocusChange', 'focusRevision = 0'] : []),
      ...actions.map((action) => action.prop),
      ...publicFields.map(([key, field]) => {
        const binding = field.as ? `${key}: ${field.as}` : key
        return (field.type === 'objects' && field.jsDefault === undefined) ||
          field.required
          ? binding
          : `${binding} = ${field.jsDefault ?? literal(field.default)}`
      }),
      'swiftStyle',
      'style',
      '...props',
    ]
    // a measured control's height arrives from SwiftUI through Fabric state and a fill
    // control takes the box it was given, so both pass style straight through. only a
    // presentation collapses, because it has no box to occupy.
    const styleProp = presentation
      ? "style={[{ position: 'absolute', width: 0, height: 0 }, style]}"
      : 'style={style}'
    const controlBody = `export function ${name}({ ${parameters.join(', ')} }: Types.${name}Props) {
${
  value?.sync
    ? `  const syncHandle = syncHandleOf<${publicValueType}>(${value.prop})\n  const synced${upper(value.prop)} = useSyncValue<${publicValueType}>(${value.prop})\n`
    : ''
}${
      // a sync prop may be a NativeState handle; validation reads the value it holds.
      value?.sync && control.validate.includes(value.prop)
        ? `  {\n    const ${value.prop} = synced${upper(value.prop)}\n${control.validate}\n  }`
        : control.validate
    }
${enumFields.map(([key, field]) => `  ${optionalEnum(field) ? `if (${key}) ` : ''}assertSwiftUIValue('iOS.${name}.${key}', '${field.enum}', ${key}, Number.parseFloat(String(Platform.Version)))`).join('\n')}
${
  // a bound control writes its native entry before its event leaves native,
  // and native may advance it during a read: publish without writing back.
  value
    ? `  const controlled = useControlled<{ value: ${tsScalar(value.type)}; eventCount: number; revision: number }>(event => ${value.sync ? `{ publishNativeSyncState(syncHandle); ${value.event}(${value.eventValue ?? 'event.value'}) }` : `${value.event}(${value.eventValue ?? 'event.value'})`}, revision)\n`
    : ''
}${
      control.focus
        ? `  if (focused !== undefined && swiftStyle?.focused !== undefined)
    throw new Error('${name} focus is controlled by both focused and swiftStyle.focused')
  const sdkFocused = swiftStyle?.focused
  const nativeSwiftStyle = sdkFocused ? { ...swiftStyle, focused: undefined } : swiftStyle
  const controlledFocus = useControlled<{ value: boolean; eventCount: number; revision: number }>(event => {
    onFocusChange?.(event.value)
    sdkFocused?.onChange(event.value)
  }, focusRevision)\n`
        : ''
    }  return <Native${name} {...props} ${styleProp}${control.decorativeWhenUnlabeled ? ' accessible={false} accessibilityElementsHidden={!props.accessibilityLabel} accessibilityRole="image"' : ''}
    swiftStyle={swiftStyleNative(${control.focus ? 'nativeSwiftStyle' : 'swiftStyle'})}
${hasSDKEvents ? '    onNativeSDKEvent={({ nativeEvent }) => dispatchSDKEvent(swiftStyle, nativeEvent.name, nativeEvent.value)}\n' : ''}
${value ? `    value={${value.sync ? syncNativeValue(value, `synced${upper(value.prop)}`) : (value.nativeValue ?? value.prop)}} acknowledgedEvent={controlled.acknowledgedEvent} revision={revision}\n` : ''}${value?.sync ? `    syncStateId={syncHandle ? getSyncStateId(syncHandle) ?? 0 : 0}\n` : ''}${
      control.focus
        ? `    focused={focused ?? sdkFocused?.value ?? false} acknowledgedFocusEvent={focused !== undefined || sdkFocused !== undefined ? controlledFocus.acknowledgedEvent : 0} focusRevision={focusRevision}\n`
        : ''
    }${nativeFields.map(([key, field]) => `    ${key}={${field.nativeValue ?? key}}`).join('\n')}
${value ? `    onNative${name}ValueChange={({ nativeEvent }) => controlled.onNativeChange(nativeEvent)}\n` : ''}${
      control.focus
        ? `    onNative${name}FocusChange={({ nativeEvent }) => controlledFocus.onNativeChange(nativeEvent)}\n`
        : ''
    }${actions
      .map((action) => {
        if (!action.object)
          return `    onNative${name}${action.event}={({ nativeEvent }) => ${action.prop}?.(${Object.keys(
            action.payload ?? {},
          )
            .map((key) =>
              action.payload?.[key] === 'jsonStrings'
                ? `JSON.parse(nativeEvent.${key}) as string[]`
                : `nativeEvent.${key}`,
            )
            .join(', ')})}\n`
        // the last variant is the default when the native type matches none.
        const variants = objectVariants(action)
        const literal = (variant: { type: string; fields: readonly string[] }) =>
          `{ type: '${variant.type}'${variant.fields
            .map(
              (field) =>
                `, ${field}: ${action.payload?.[field] === 'jsonStrings' ? `JSON.parse(nativeEvent.${field}) as string[]` : `nativeEvent.${field}`}`,
            )
            .join('')} }`
        let mapped = literal(variants[variants.length - 1])
        for (let index = variants.length - 2; index >= 0; index--)
          mapped = `nativeEvent.type === '${variants[index].type}' ? ${literal(variants[index])} : ${mapped}`
        return `    onNative${name}${action.event}={({ nativeEvent }) => ${action.prop}?.(${mapped})}\n`
      })
      .join('')}  />
}
`
    const controlImports = [
      ...(enumFields.length ? ["import { Platform } from 'react-native'"] : []),
      ...(value || control.focus
        ? ["import { useControlled } from '../../controlled'"]
        : []),
      ...(enumFields.length ? ["import { assertSwiftUIValue } from '../swiftui'"] : []),
      `import { swiftStyleNative${hasSDKEvents ? ', dispatchSDKEvent' : ''} } from '../swiftStyleNative'`,
      "import type * as Types from '../controlTypes'",
      ...(control.adapterImports ?? []).map((line) =>
        line.replaceAll("'../", "'../../").replaceAll("'./", "'../"),
      ),
      ...(value?.sync
        ? [
            "import { getSyncStateId, isSyncState, publishNativeSyncState } from '../../syncStore'",
            "import { syncHandleOf, useSyncValue } from '../../syncNativeState'",
          ]
        : []),
      `import Native${name} from '../../specs/${nativeName}NativeComponent'`,
    ]
    outputs.set(
      `src/platform/generated/controls/${name}.native.tsx`,
      header + controlImports.join('\n') + '\n\n' + controlBody,
    )
    controlBarrel.push(`export { ${name} } from './controls/${name}.native'`)
    const swiftFields = nativeFields
      .map(
        ([key, field]) =>
          `  @Published var ${key}: ${swiftType(field)} = ${field.type === 'objects' ? '[]' : field.type === 'color' ? 'nil' : literal(field.default)}`,
      )
      .join('\n')
    const configure = [
      ...(value
        ? [
            { label: '_ value', type: swiftScalar(value.type) },
            { label: 'acknowledgedEvent', type: 'Int' },
            { label: 'revision', type: 'Int' },
          ]
        : []),
      ...(value?.sync ? [{ label: 'syncStateId', type: 'Int' }] : []),
      ...(control.focus
        ? [
            { label: 'focused', type: 'Bool' },
            { label: 'acknowledgedFocusEvent', type: 'Int' },
            { label: 'focusRevision', type: 'Int' },
          ]
        : []),
      ...plainFields.map(([key, field]) => ({ label: key, type: swiftType(field) })),
    ]
    // objective-c names the selector from the first label, so it is always unlabeled.
    if (!value && configure.length) configure[0].label = `_ ${configure[0].label}`
    const guards = ['active']
    if (swiftBody !== null)
      outputs.set(
        `ios/Generated/${nativeName}View.swift`,
        header +
          `import SwiftUI
import UIKit${(control.imports ?? []).map((framework) => `\nimport ${framework}`).join('')}

private final class ${name}Model: ObservableObject {
${value ? `  @Published var controlled = OneNativeControlled<${swiftScalar(value.type)}>(${literal(value.initial)})\n` : ''}${
            control.focus
              ? '  @Published var controlledFocus = OneNativeControlled<Bool>(false)\n'
              : ''
          }${swiftFields}
  @Published var accessibility = OneNativeAccessibility()
  @Published var swiftStyle = OneNativeStyle()
  var active = false
${control.modelLifecycle?.declarations ?? ''}${hasSDKEvents ? '  var onSDKEvent: ((String, String) -> Void)?\n  func emitSDKEvent(_ name: String, _ value: String) { if active { onSDKEvent?(name, value) } }\n' : ''}
${
  value?.sync
    ? `  var syncStateId: Int = 0
  private var syncToken: Int = 0
  func bindSyncState(_ id: Int) {
    if id == syncStateId { return }
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(Int32(syncStateId), token: syncToken) }
    syncStateId = id
    syncToken = 0
    if id == 0 { return }
    if let current = OneNativeSyncRegistry.get(Int32(id)) as? ${swiftScalar(value.type)} { controlled.adopt(current) }
    syncToken = OneNativeSyncRegistry.observe(Int32(id)) { [weak self] value in
      guard let self, let next = value as? ${swiftScalar(value.type)} else { return }
      self.controlled.adopt(next)
    }
  }
  deinit {
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(Int32(syncStateId), token: syncToken) }
  }
`
    : ''
}${
            value
              ? `  var onChange: ((${swiftScalar(value.type)}, Int, Int) -> Void)?\n  func change(_ value: ${swiftScalar(value.type)}) {\n    guard ${[...guards, 'controlled.value != value'].join(', ')} else { return }\n    controlled.change(value)\n${value.sync ? `    if syncStateId != 0 { OneNativeSyncRegistry.set(Int32(syncStateId), value: value as NSObject) }\n` : ''}    onChange?(value, controlled.eventCount, controlled.revision)\n  }\n`
              : ''
          }${
            control.focus
              ? `  var hasNativeFocus = false
  var onFocusChange: ((Bool, Int, Int) -> Void)?
  func changeFocus(_ value: Bool) {
    hasNativeFocus = value
    guard ${[...guards, 'controlledFocus.value != value'].join(', ')} else { return }
    controlledFocus.change(value)
    onFocusChange?(value, controlledFocus.eventCount, controlledFocus.revision)
  }
`
              : ''
          }${actions
            .map((action) => {
              const entries = Object.entries(action.payload ?? {})
              const types = [...entries.map(([, type]) => swiftScalar(type)), 'Int']
              return `  var on${action.event}: ((${types.join(', ')}) -> Void)?
  private var ${lower(action.event)}Count = 0
  func ${lower(action.event)}(${entries.map(([key, type]) => `_ ${key}: ${swiftScalar(type)}`).join(', ')}) {
    guard ${guards.join(', ')} else { return }
    ${lower(action.event)}Count += 1
    on${action.event}?(${[...entries.map(([key]) => key), `${lower(action.event)}Count`].join(', ')})
  }
`
            })
            .join('')}}
@objcMembers public final class ${nativeName}View: UIView, OneNativeComposable${slot ? ', OneNativeCompositionParent' : ''}${control.focus ? ', OneNativeFocusedContent' : ''} {
${hasSDKEvents ? '  public var onSDKEvent: ((String, String) -> Void)?\n' : ''}
${value ? `  public var onChange: ((${swiftScalar(value.type)}, Int, Int) -> Void)?\n` : ''}${
            control.focus
              ? '  public var onFocusChange: ((Bool, Int, Int) -> Void)?\n'
              : ''
          }${actions
            .map(
              (action) =>
                `  public var on${action.event}: ((${[...Object.values(action.payload ?? {}).map(swiftScalar), 'Int'].join(', ')}) -> Void)?\n`,
            )
            .join('')}  private var model = ${name}Model()
${controlledPresentation ? '  private var presenterOpen = false\n' : ''}${
            slot
              ? `  private let ${slot.name} = OneNativeChildren()
  private var childViews: [UIView] = []
  public var compositionActive: Bool { model.active }
`
              : ''
          }${control.focus ? '  @nonobjc var containsComposedFocus: Bool { model.hasNativeFocus }\n' : ''}${measured ? '  public var onHeight: ((CGFloat) -> Void)?\n' : ''}${layer ? `  public override class var layerClass: AnyClass { ${layer.type}.self }\n` : ''}${`  private var controller: OneNativeHostingController<${measured ? 'OneNativeMeasuredStandalone' : 'OneNativeStandalone'}<${name}Content>>?`}
  public override init(frame: CGRect) {${
    control.nonInteractive
      ? `
    super.init(frame: frame)
    isUserInteractionEnabled = false
  `
      : ' super.init(frame: frame) '
  }}
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next { model.accessibility = next }
${layer ? '    applyStandaloneAccessibility()\n' : ''}  }
  public func configureStyle(_ style: [String: Any]) {
    let next = OneNativeStyle(dictionary: style)
    if model.swiftStyle != next {
      let previousRows = model.swiftStyle.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      let nextRows = next.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      model.swiftStyle = next
      if previousRows != nextRows { compositionParent?.refreshRow(for: self) }
${layer ? '      updateHost()\n' : ''}    }
  }
  public func configure(${configure.map((parameter) => `${parameter.label}: ${parameter.type}`).join(', ')}) {
${value ? '    if let next = model.controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) { model.controlled = next }\n' : ''}${value?.sync ? '    model.bindSyncState(syncStateId)\n' : ''}${
            control.focus
              ? '    if let next = model.controlledFocus.applying(focused, acknowledged: acknowledgedFocusEvent, revision: focusRevision) { model.controlledFocus = next }\n'
              : ''
          }${plainFields
            .map(([key]) => `    if model.${key} != ${key} { model.${key} = ${key} }`)
            .join('\n')}
${layer ? '    updateHost()\n' : controlledPresentation ? '    if model.controlled.value && window != nil { updateHost() }\n' : ''}  }
${arrayFields
  .map(([key, field]) => {
    if (field.type === 'strings') {
      const custom = control.setBody?.[key]
      if (custom !== undefined)
        return `  public func set${upper(key)}(_ items: [String]) {\n    ${custom}${layer ? '\n    updateHost()' : ''}\n  }`
      return `  public func set${upper(key)}(_ items: [String]) { if model.${key} != items { model.${key} = items }${layer ? '; updateHost()' : ''} }`
    }
    const payload = payloadOf(field)
    return `  public func set${upper(key)}(_ items: [[String: Any]]) { model.${key} = items.map { OneNative${payload.name}(${Object.entries(
      payload.element,
    )
      .map(([name, type]) => `${name}: $0["${name}"] as! ${swiftScalar(type)}`)
      .join(', ')}) } }`
  })
  .join('\n')}

${
  slot
    ? `  public func insertChild(_ child: UIView, at index: Int) {
    precondition(${slot.accepts.map((name) => `child is OneNative${name}View`).join(' || ')}, "iOS.${name} accepts ${slot.accepts.join(', ')} children")
    guard let composable = child as? OneNativeComposable else {
      preconditionFailure("One Native child must support composition")
    }
    let at = min(index, childViews.count)
    childViews.insert(child, at: at)
    composable.composeInto(self)
    ${slot.name}.items.insert(
      OneNativeComposedChild(id: String(describing: ObjectIdentifier(child)),
        sourceID: ObjectIdentifier(child), content: composable.compositionContent()), at: at)
  }
  public func removeChild(_ child: UIView) {
    guard let index = childViews.firstIndex(where: { $0 === child }) else { return }
    childViews.remove(at: index)
    (child as? OneNativeComposable)?.decompose()
    ${slot.name}.items.removeAll { $0.sourceID == ObjectIdentifier(child) }
  }
`
    : ''
}  private weak var compositionParent: OneNativeCompositionParent?
  public func compositionContent() -> AnyView { AnyView(${name}Content(${contentArguments})) }
  // composed, activation follows the parent: a subtree mounted before root attachment
  // stays silent until the root attaches.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    controller?.detach(); controller = nil
    compositionParent = parent
${layer ? '    applyStandaloneAccessibility()\n' : ''}    bindCallbacks()
    ${slot ? 'propagateActive(parent.compositionActive)' : 'model.active = parent.compositionActive'}
  }
  public func decompose() { compositionParent = nil; ${slot ? 'propagateActive(false)' : 'model.active = false'} }
${
  slot
    ? `  public func propagateActive(_ active: Bool) {
    model.active = active
    for child in childViews { (child as? OneNativeComposable)?.propagateActive(active) }
  }`
    : '  public func propagateActive(_ active: Bool) { model.active = active }'
}
  public override func didMoveToWindow() { super.didMoveToWindow(); updateHost() }
  public override func layoutSubviews() { super.layoutSubviews(); updateHost() }
  private func bindCallbacks() {
${hasSDKEvents ? '    model.onSDKEvent = { [weak self] name, value in self?.onSDKEvent?(name, value) }\n' : ''}
${value ? '    model.onChange = { [weak self] value, count, revision in self?.onChange?(value, count, revision) }\n' : ''}${
            control.focus
              ? '    model.onFocusChange = { [weak self] value, count, revision in self?.onFocusChange?(value, count, revision) }\n'
              : ''
          }${actions
            .map((action) => {
              const names = [
                ...Object.keys(action.payload ?? {}),
                lower(action.event) + 'Count',
              ]
              return `    model.on${action.event} = { [weak self] ${names.join(', ')} in self?.on${action.event}?(${names.join(', ')}) }\n`
            })
            .join('')}  }
${
  layer
    ? `  private func updateHost() {
    // composed views never join the view hierarchy, so their own layer never draws
    guard compositionParent == nil, let layer = self.layer as? ${layer.type} else { return }
    // swiftStyle modifiers apply to the SwiftUI body, so a styled view hosts it over a cleared layer
    let hosted = model.swiftStyle != OneNativeStyle()
    CATransaction.begin()
    CATransaction.setDisableActions(true)
    if hosted { ${layer.clear} } else {
    ${layer.update}
    }
    CATransaction.commit()
    if hosted && window != nil {
      if controller == nil {
        bindCallbacks()
        controller = OneNativeHostingController(rootView: OneNativeStandalone(content: ${name}Content(${contentArguments})))
      }
      controller?.attach(to: self)
    } else if hosted {
      controller?.hostLeftWindow(self)
    } else {
      controller?.detach(); controller = nil
    }
    model.active = controller?.isAttached == true
    applyStandaloneAccessibility()
  }
  // a standalone layer has no SwiftUI tree to carry the accessibility modifier
  private func applyStandaloneAccessibility() {
    let info = model.accessibility
    let exposed = compositionParent == nil && controller == nil${control.decorativeWhenUnlabeled ? ' && !info.label.isEmpty' : ''}
    isAccessibilityElement = exposed
    accessibilityLabel = exposed ? info.label : nil
    accessibilityHint = exposed && !info.hint.isEmpty ? info.hint : nil
    accessibilityValue = exposed && !info.value.isEmpty ? info.value : nil
    accessibilityIdentifier = exposed && !info.identifier.isEmpty ? info.identifier : nil
  }
`
    : `  private func updateHost() {
    guard compositionParent == nil else { return }
    ${slot ? 'propagateActive(false)' : 'model.active = false'}
    guard window != nil else { controller?.hostLeftWindow(self); return }
    if controller == nil {
      bindCallbacks()
      controller = OneNativeHostingController(rootView: ${measured ? `OneNativeMeasuredStandalone(content: ${name}Content(${contentArguments}), onHeight: { [weak self] height in self?.onHeight?(height) })` : `OneNativeStandalone(content: ${name}Content(${contentArguments}))`})
    }
    ${
      controlledPresentation
        ? 'controller?.attachPresenter(to: self, keepingPlace: presenterOpen && model.controlled.value)\n    presenterOpen = model.controlled.value'
        : 'controller?.attach(to: self)'
    }
    ${slot ? 'propagateActive(controller?.isAttached == true)' : 'model.active = controller?.isAttached == true'}
  }
`
}  public func reset() {
    compositionParent = nil
${
  slot
    ? `    for child in childViews { (child as? OneNativeComposable)?.decompose() }
    childViews.removeAll()
    ${slot.name}.items = []
`
    : ''
}${control.modelLifecycle?.reset ?? ''}    model.active = false${hasSDKEvents ? '; model.onSDKEvent = nil' : ''}${value ? '; model.onChange = nil' : ''}${control.focus ? '; model.onFocusChange = nil' : ''}${actions.map((action) => `; model.on${action.event} = nil`).join('')}
${
  controlledPresentation
    ? '    if presenterOpen && model.controlled.value { controller?.presentedViewController?.dismiss(animated: false) }\n    presenterOpen = false\n'
    : presentation
      ? '    controller?.presentedViewController?.dismiss(animated: false)\n'
      : ''
}    controller?.detach(); controller = nil; model = ${name}Model()${layer ? '\n    // a recycled view keeps its layer contents until the next prop change\n    updateHost()' : ''}
  }
}
private struct ${name}Content: View {
  @ObservedObject var model: ${name}Model
${slot ? `  @ObservedObject var ${slot.name}: OneNativeChildren\n` : ''}${control.focus ? '  @FocusState private var focused: Bool\n' : ''}  var body: some View {
    ${swiftBody}
${
  control.focus
    ? `      .focused($focused)
      .onChange(of: focused) { _, isFocused in
        model.changeFocus(isFocused)
      }
      .onChange(of: model.controlledFocus.value) { _, isFocused in
        if focused != isFocused { focused = isFocused }
      }
      .onAppear {
        if model.controlledFocus.value { focused = true }
      }
`
    : ''
}      .oneNativeAccessibility(model.accessibility${control.decorativeWhenUnlabeled ? ', decorativeWhenUnlabeled: true' : ''})
      .oneNativeStyle(model.swiftStyle${hasSDKEvents ? ', emit: model.emitSDKEvent' : ''})
  }
}
${control.extraSwift ?? ''}
`,
      )
    if (measured) {
      outputs.set(
        `cpp/${nativeName}ShadowNode.h`,
        header +
          `#pragma once
#ifdef __cplusplus
#include <react/renderer/components/OneNativeSpec/EventEmitters.h>
#include <react/renderer/components/OneNativeSpec/Props.h>
#include "OneNativeMeasuredShadowNode.h"
namespace facebook::react {
extern const char ${nativeName}ComponentName[];
using ${nativeName}ShadowNode = OneNativeMeasuredShadowNode<${nativeName}ComponentName, ${nativeName}Props, ${nativeName}EventEmitter>;
using ${nativeName}ComponentDescriptor = OneNativeMeasuredComponentDescriptor<${nativeName}ShadowNode>;
}
#endif
`,
      )
      outputs.set(
        `cpp/${nativeName}ShadowNode.cpp`,
        header +
          `#include "${nativeName}ShadowNode.h"

namespace facebook::react {
extern const char ${nativeName}ComponentName[] = "${nativeName}";
}
`,
      )
    }
    outputs.set(
      `ios/Generated/${nativeName}ComponentView.h`,
      header +
        `#ifdef __cplusplus
#import <React/RCTViewComponentView.h>
@interface ${nativeName}ComponentView : RCTViewComponentView
@end
#endif
`,
    )
    const objcScalar = (type: ActionPayloadType) =>
      ({
        string: 'NSString *',
        boolean: 'BOOL ',
        Double: 'double ',
        jsonStrings: 'NSString *',
      })[type]
    const cppScalar = (type: ActionPayloadType, name: string) =>
      ({
        string: `std::string(${name}.UTF8String)`,
        boolean: `(bool)${name}`,
        Double: `(double)${name}`,
        jsonStrings: `std::string(${name}.UTF8String)`,
      })[type]
    const convert = (key: string, type: string) =>
      type === 'string'
        ? `RCTNSStringFromString(next.${key})`
        : type === 'color'
          ? `next.${key} ? RCTUIColorFromSharedColor(next.${key}) : nil`
          : `next.${key}`
    const call = [
      ...(value
        ? [
            { label: '', expression: convert('value', value.type) },
            { label: 'acknowledgedEvent', expression: 'next.acknowledgedEvent' },
            { label: 'revision', expression: 'next.revision' },
          ]
        : []),
      ...(value?.sync ? [{ label: 'syncStateId', expression: 'next.syncStateId' }] : []),
      ...(control.focus
        ? [
            { label: 'focused', expression: 'next.focused' },
            {
              label: 'acknowledgedFocusEvent',
              expression: 'next.acknowledgedFocusEvent',
            },
            { label: 'focusRevision', expression: 'next.focusRevision' },
          ]
        : []),
      ...plainFields.map(([key, field]) => ({
        label: key,
        expression: convert(key, field.type),
      })),
    ]
    outputs.set(
      `ios/Generated/${nativeName}ComponentView.mm`,
      header +
        `#import "${nativeName}ComponentView.h"
#import <React/RCTView.h>
#import "One-Swift.h"
${value?.sync ? `#import "OneNativeSyncBridge.h"\n` : ''}${measured ? `#import "${nativeName}ShadowNode.h"\n#import "OneNativeMeasuredHeight.h"` : '#import <react/renderer/components/OneNativeSpec/ComponentDescriptors.h>'}
#import <react/renderer/components/OneNativeSpec/EventEmitters.h>
#import <React/RCTConversions.h>
#import "OneNativeStyleDictionary.h"
using namespace facebook::react;
@implementation ${nativeName}ComponentView { ${nativeName}View *_nativeView;${measured ? ' OneNativeMeasuredHeight *_measured;' : ''}${arrayFields.map(([key]) => ` BOOL _${key}Dirty;`).join('')}${value?.sync ? ' int32_t _syncStateId;' : ''} }
+ (ComponentDescriptorProvider)componentDescriptorProvider { return concreteComponentDescriptorProvider<${nativeName}ComponentDescriptor>(); }
- (NSObject *)accessibilityElement { return _nativeView; }${
          measured
            ? `
- (void)updateState:(State::Shared const &)state oldState:(State::Shared const &)oldState { [_measured adopt:state]; }`
            : ''
        }
- (instancetype)initWithFrame:(CGRect)frame {
  if (self = [super initWithFrame:frame]) {
    _props = std::make_shared<const ${nativeName}Props>();
${arrayFields.map(([key]) => `    _${key}Dirty = YES;\n`).join('')}${measured ? '    _measured = [OneNativeMeasuredHeight new];\n' : ''}    _nativeView = [${nativeName}View new]; self.contentView = _nativeView;
${callbacks ? `    __weak ${nativeName}ComponentView *weakSelf = self;\n` : ''}${
          hasSDKEvents
            ? `    _nativeView.onSDKEvent = ^(NSString *name, NSString *value) {
      ${nativeName}ComponentView *strongSelf = weakSelf;
      if (!strongSelf || !strongSelf->_eventEmitter) return;
      auto emitter = std::static_pointer_cast<const ${nativeName}EventEmitter>(strongSelf->_eventEmitter);
      emitter->onNativeSDKEvent({.name = std::string(name.UTF8String), .value = std::string(value.UTF8String)});
    };\n`
            : ''
        }${
          measured
            ? `    _nativeView.onHeight = ^(CGFloat height) {
      ${nativeName}ComponentView *strongSelf = weakSelf;
      if (strongSelf) [strongSelf->_measured update:height];
    };\n`
            : ''
        }${
          value
            ? `    _nativeView.onChange = ^(${objcScalar(value.type)}value, NSInteger eventCount, NSInteger revision) {
      ${nativeName}ComponentView *strongSelf = weakSelf;
${value.sync ? `      if (strongSelf && strongSelf->_syncStateId != 0) { OneNativeSyncDidSetExternally(strongSelf->_syncStateId); }\n` : ''}      if (!strongSelf || !strongSelf->_eventEmitter) return;
      auto emitter = std::static_pointer_cast<const ${nativeName}EventEmitter>(strongSelf->_eventEmitter);
      emitter->onNative${name}ValueChange({.value = ${cppScalar(value.type, 'value')}, .eventCount = (int)eventCount, .revision = (int)revision});
    };
`
            : ''
        }${
          control.focus
            ? `    _nativeView.onFocusChange = ^(BOOL value, NSInteger eventCount, NSInteger revision) {
      ${nativeName}ComponentView *strongSelf = weakSelf;
      if (!strongSelf || !strongSelf->_eventEmitter) return;
      auto emitter = std::static_pointer_cast<const ${nativeName}EventEmitter>(strongSelf->_eventEmitter);
      emitter->onNative${name}FocusChange({.value = (bool)value, .eventCount = (int)eventCount, .revision = (int)revision});
    };
`
            : ''
        }${actions
          .map((action) => {
            const entries = Object.entries(action.payload ?? {})
            return `    _nativeView.on${action.event} = ^(${[...entries.map(([key, type]) => `${objcScalar(type)}${key}`), 'NSInteger eventCount'].join(', ')}) {
      ${nativeName}ComponentView *strongSelf = weakSelf;
      if (!strongSelf || !strongSelf->_eventEmitter) return;
      auto emitter = std::static_pointer_cast<const ${nativeName}EventEmitter>(strongSelf->_eventEmitter);
      emitter->onNative${name}${action.event}({${[...entries.map(([key, type]) => `.${key} = ${cppScalar(type, key)}`), '.eventCount = (int)eventCount'].join(', ')}});
    };
`
          })
          .join('')}  }
  return self;
}
- (void)updateProps:(Props::Shared const &)props oldProps:(Props::Shared const &)oldProps {
  const auto &next = *std::static_pointer_cast<const ${nativeName}Props>(props);
${arrayFields.length ? `  const auto &previous = *std::static_pointer_cast<const ${nativeName}Props>(_props);\n` : ''}${arrayFields
          .map(([key, field]) => {
            if (field.type === 'strings')
              return `  bool ${key}Changed = _${key}Dirty || previous.${key}.size() != next.${key}.size();
  if (!${key}Changed) for (size_t i = 0; i < next.${key}.size(); i++) {
    if (previous.${key}[i] != next.${key}[i]) { ${key}Changed = true; break; }
  }
  if (${key}Changed) {
    NSMutableArray *${key} = [NSMutableArray new];
    for (const auto &item : next.${key}) [${key} addObject:RCTNSStringFromString(item)];
    [_nativeView set${upper(key)}:${key}];
    _${key}Dirty = NO;
  }`
            const element = Object.keys(payloadOf(field).element)
            return `  bool ${key}Changed = _${key}Dirty || previous.${key}.size() != next.${key}.size();
  if (!${key}Changed) for (size_t i = 0; i < next.${key}.size(); i++) {
    if (${element.map((field) => `previous.${key}[i].${field} != next.${key}[i].${field}`).join(' || ')}) { ${key}Changed = true; break; }
  }
  if (${key}Changed) {
    NSMutableArray *${key} = [NSMutableArray new];
    for (const auto &item : next.${key}) [${key} addObject:@{${Object.entries(
      payloadOf(field).element,
    )
      .map(
        ([field, type]) =>
          `@"${field}": ${type === 'string' ? `RCTNSStringFromString(item.${field})` : `@(item.${field})`}`,
      )
      .join(', ')}}];
    [_nativeView set${upper(key)}:${key}];
    _${key}Dirty = NO;
  }`
          })
          .join('\n')}

  [_nativeView configureAccessibility:RCTNSStringFromString(next.accessibilityLabel)
    hint:RCTNSStringFromString(next.accessibilityHint)
    value:RCTNSStringFromString(next.accessibilityValue.text.value_or(""))
    identifier:RCTNSStringFromString(next.testId)];
  [_nativeView configureStyle:OneNativeStyleDictionary(next.swiftStyle)];
${value?.sync ? `  _syncStateId = next.syncStateId;\n` : ''}${
          call.length
            ? `  [_nativeView configure:${call[0].expression}
    ${call
      .slice(1)
      .map((argument) => `${argument.label}:${argument.expression}`)
      .join(' ')}];\n`
            : ''
        }
  [super updateProps:props oldProps:oldProps];
  // the swiftui element that is the control carries testID (OneNativeAccessibility), so a test
  // taps the control and not the centre of its wider host. the host keeps it only while
  // that element is hidden.
  self.accessibilityIdentifier = nil;
  _nativeView.accessibilityIdentifier = ${
    control.decorativeWhenUnlabeled
      ? 'next.accessibilityLabel.empty() && !next.testId.empty() ? RCTNSStringFromString(next.testId) : nil'
      : 'nil'
  };
}
- (void)prepareForRecycle { [super prepareForRecycle]; [_nativeView reset];${measured ? ' [_measured reset];' : ''}${arrayFields.map(([key]) => ` _${key}Dirty = YES;`).join('')} }
${
  slot
    ? `- (UIView *)composableFor:(UIView<RCTComponentViewProtocol> *)child {
  UIView *content = [child isKindOfClass:RCTViewComponentView.class] ? ((RCTViewComponentView *)child).contentView : nil;
  if (content == nil)
    [NSException raise:@"OneNativeInvalidChild" format:@"iOS.${name} requires One Native children"];
  return content;
}
- (void)mountChildComponentView:(UIView<RCTComponentViewProtocol> *)child index:(NSInteger)index {
  [_nativeView insertChild:[self composableFor:child] at:index];
}
- (void)unmountChildComponentView:(UIView<RCTComponentViewProtocol> *)child index:(NSInteger)index {
  [_nativeView removeChild:[self composableFor:child]];
}
`
    : ''
}@end
`,
    )
  }
  if (Object.keys(payloads).length)
    outputs.set(
      'ios/Generated/OneNativePayloads.swift',
      header +
        Object.entries(payloads)
          .map(([name, payload]) => {
            const fields = Object.entries(payload.element)
            const parameters = fields.map(([key, type]) => `${key}: ${swiftScalar(type)}`)
            return [
              '@usableFromInline',
              `struct OneNative${name}: Equatable {`,
              ...parameters.map((field) => '  let ' + field),
              '',
              '  @usableFromInline',
              `  init(${parameters.join(', ')}) {`,
              ...fields.map(([key]) => `    self.${key} = ${key}`),
              '  }',
              '}',
            ].join('\n')
          })
          .join('\n') +
        '\n',
    )
  // the non-iOS entry throws the same way for every control, so it follows the catalog.
  outputs.set(
    'src/platform/generated/unsupportedControls.ts',
    header +
      "import type * as Types from './controlTypes'\n" +
      controls
        .map(
          (
            control,
          ) => `function ${control.name}(_props: Types.${control.name}Props): never {
  throw new Error('iOS.${control.name} requires an iOS native build')
}\n`,
        )
        .join('') +
      `export const unsupportedControls = { ${controls.map((control) => control.name).join(', ')} }\n`,
  )
  outputs.set('src/platform/generated/controlTypes.ts', types)
  outputs.set(
    'src/platform/generated/Controls.native.tsx',
    controlBarrel.join('\n') + '\n',
  )
  return { schema, payloads }
}
