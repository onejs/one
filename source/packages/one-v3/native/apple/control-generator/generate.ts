import { execFileSync } from 'node:child_process'
import console from 'node:console'
import {
  existsSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  unlinkSync,
  writeFileSync,
} from 'node:fs'
import { join, resolve } from 'node:path'
import process from 'node:process'
import { parseArgs } from 'node:util'
import { readControlModuleGraph, sdkVersion } from '../sdk-generator/graph'
import {
  tabConstructor,
  components,
  frameworks,
  menuMethods,
  fields,
  enumTypes,
  modifiers,
  styleModifiers,
  styleFields,
  nodes,
} from './catalog'
import { controls as curatedControls } from './controlCatalog'
import { deriveModifiers, deriveViewSlots, deriveViews } from './deriveSDK'
import { animatorComponents, emitAnimators } from './emitAnimators'
import { emitContainerHosts } from './emitContainerHosts'
import {
  containerComponents,
  contentComponents,
  emitContainers,
  environmentMethods,
} from './emitContainers'
import { emitControls } from './emitControls'
import { emitMenuHost } from './emitMenuHost'
import { emitNativeBatches } from './emitNativeBatches'
import { emitNavigationHost } from './emitNavigation'
import { emitPopover, popoverComponents, popoverMethods } from './emitPopover'
import { emitSheet, sheetComponents, sheetMethods } from './emitSheet'
import { emitStyle } from './emitStyle'
import { emitTabViewHost } from './emitTabViewHost'
import {
  readInventory,
  ios,
  present,
  selectConstructor,
  selectModifier,
  type Declaration,
} from './inventory'
import {
  componentStub,
  fileGroups,
  frameworkGroups,
  gate,
  linkSetCondition,
} from './linkSet'
import { sdkGuard } from './sdkGuard'

// one v2 aaba81eee013, with the menu host recipe from 736c6ab393.

// the floor the package targets. everything the SDK marks at or below it needs no gate, so
// raising this deletes availability branches rather than adding them. schema.json carries it
// forward and One.podspec reads it from there, so this is the only place it is set.
const MINIMUM_IOS = 17
// the ceiling the checked-in bindings must compile against. CI pins an Xcode on this SDK
// major, so symbols introduced above it are skipped and every newer toolchain produces
// identical output. bump this when CI moves to a newer Xcode, then regenerate.
const MAXIMUM_IOS = 27

const { values, positionals } = parseArgs({
  options: {
    check: { type: 'boolean' },
    'out-dir': { type: 'string' },
  },
  allowPositionals: true,
})
const output = values['out-dir']
  ? resolve(values['out-dir'])
  : resolve(import.meta.dir, '../ios/Generated')
const xcode = execFileSync('xcodebuild', ['-version'], {
  encoding: 'utf8',
  windowsHide: true,
}).trim()
const sdkBuild = execFileSync(
  'xcrun',
  ['--sdk', 'iphonesimulator', '--show-sdk-build-version'],
  { encoding: 'utf8', windowsHide: true },
).trim()
if (
  xcode !== 'Xcode 27.1\nBuild version 27A9269' ||
  sdkVersion() !== '27.1' ||
  sdkBuild !== '24A94403'
)
  throw new Error(
    `One control generation requires Xcode 27.1 (27A9269), iPhoneSimulator SDK 27.1 (24A94403). Found ${xcode}, SDK ${sdkVersion()} (${sdkBuild}).`,
  )

const { inventory } = readInventory()
const importedCases: Declaration[] = []
const eventClassTypes = new Set(
  inventory.flatMap((method) =>
    method.kind === 'func' && method.owner.split('.').at(-1) === 'View'
      ? method.parameters.flatMap((parameter) => {
          const type =
            /^@escaping \((?:_ [A-Za-z]\w*: )?([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)+)\) -> (?:Swift\.Void|\(\))$/.exec(
              parameter.type,
            )?.[1]
          return type ? [type] : []
        })
      : [],
  ),
)
for (const module of [
  'UIKit',
  'PhotosUI',
  'Photos',
  'GameController',
  'RealityFoundation',
  'DeveloperToolsSupport',
  'Foundation',
  'AVKit',
  'StoreKit',
  'MapKit',
]) {
  const graph = await readControlModuleGraph(module)
  const classNames = new Map(
    graph.symbols
      .filter((symbol) => symbol.kind.identifier === 'swift.class')
      .map((symbol) => [
        symbol.identifier.precise,
        `${module}.${symbol.pathComponents.join('.')}`,
      ]),
  )
  const parentClasses = new Map(
    (graph.relationships ?? [])
      .filter(
        (relationship) =>
          relationship.kind === 'inheritsFrom' &&
          classNames.has(relationship.source) &&
          classNames.has(relationship.target),
      )
      .map((relationship) => [relationship.source, classNames.get(relationship.target)!]),
  )
  for (const symbol of graph.symbols) {
    const [owner, name] = symbol.pathComponents
    const declaration =
      symbol.declarationFragments?.map((part) => part.spelling).join('') ?? ''
    const iosAvailability = symbol.availability?.find((entry) => entry.domain === 'iOS')
    if (iosAvailability?.isUnconditionallyUnavailable) continue
    const introduced = iosAvailability?.introduced
    const attributes = introduced
      ? [`@available(iOS ${introduced.major}.${introduced.minor ?? 0}, *)`]
      : []
    if (
      symbol.kind.identifier === 'swift.class' &&
      symbol.pathComponents.length > 1 &&
      parentClasses.has(symbol.identifier.precise)
    )
      importedCases.push({
        module,
        owner: symbol.pathComponents.slice(0, -1).join('.'),
        name: symbol.pathComponents.at(-1)!,
        kind: 'class',
        parameters: [],
        line: 0,
        inheritedTypes: [parentClasses.get(symbol.identifier.precise)!],
        attributes,
      })
    if (
      symbol.kind.identifier === 'swift.init' &&
      symbol.pathComponents.length > 2 &&
      /^init\([^()]*\)$/.test(declaration)
    ) {
      const owner = symbol.pathComponents.slice(0, -1).join('.')
      const className = `${module}.${owner}`
      if ([...classNames.values()].includes(className)) {
        const parameters = declaration
          .slice(5, -1)
          .split(', ')
          .filter(Boolean)
          .map((entry) => {
            const match = /^([A-Za-z_]\w*): ([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)$/.exec(
              entry,
            )
            if (!match) return
            const type =
              match[2] === 'String'
                ? 'Swift.String'
                : ['Bool', 'Int', 'Double', 'Float'].includes(match[2])
                  ? `Swift.${match[2]}`
                  : match[2].startsWith(`${symbol.pathComponents[0]}.`)
                    ? `${module}.${match[2]}`
                    : match[2]
            return { label: match[1], name: match[1], type }
          })
        if (parameters.length && parameters.every((parameter) => parameter !== undefined))
          importedCases.push({
            module,
            owner,
            name: 'init',
            kind: 'init',
            parameters,
            line: 0,
            attributes,
          })
      }
    }
    if (
      symbol.pathComponents.length === 2 &&
      symbol.kind.identifier === 'swift.init' &&
      declaration === 'init(coordinate: CLLocationCoordinate2D)'
    )
      importedCases.push({
        module,
        owner,
        name: 'init',
        kind: 'init',
        parameters: [
          {
            label: 'coordinate',
            name: 'coordinate',
            type: 'CoreLocation.CLLocationCoordinate2D',
          },
        ],
        line: 0,
        attributes,
      })
    if (
      symbol.pathComponents.length === 2 &&
      symbol.kind.identifier === 'swift.property'
    ) {
      const asyncResult =
        /^var ([A-Za-z]\w*): ([A-Za-z]\w*)\? \{ get async throws \}$/.exec(declaration)
      if (asyncResult && asyncResult[1] === name)
        importedCases.push({
          module,
          owner,
          name,
          kind: 'var',
          type: `${module}.${asyncResult[2]}?`,
          parameters: [],
          line: 0,
          attributes: [...attributes, '@async'],
        })
    }
    if (
      symbol.kind.identifier === 'swift.enum.case' &&
      symbol.pathComponents.length > 2
    ) {
      const owner = symbol.pathComponents.slice(0, -1).join('.')
      importedCases.push({
        module,
        owner,
        name: symbol.pathComponents.at(-1)!,
        kind: 'static',
        type: `${module}.${owner}`,
        parameters: [],
        line: 0,
        attributes,
      })
    }
    const staticFactory =
      symbol.pathComponents.length === 2 &&
      symbol.kind.identifier === 'swift.type.method' &&
      /^(?:class|static) func ([A-Za-z]\w*)\(\) -> ([A-Za-z]\w*)$/.exec(declaration)
    if (staticFactory && staticFactory[2] === owner)
      importedCases.push({
        module,
        owner,
        name: staticFactory[1],
        kind: 'func',
        isStatic: true,
        type: `${module}.${owner}`,
        parameters: [],
        line: 0,
        attributes,
      })
    if (
      symbol.pathComponents.length === 1 &&
      ((symbol.kind.identifier === 'swift.class' &&
        eventClassTypes.has(`${module}.${owner}`)) ||
        (module === 'AVKit' && symbol.kind.identifier === 'swift.enum'))
    ) {
      importedCases.push({
        module,
        owner: '',
        name: owner,
        kind: symbol.kind.identifier === 'swift.class' ? 'class' : 'enum',
        parameters: [],
        line: 0,
        attributes:
          symbol.kind.identifier === 'swift.enum'
            ? [...attributes, '@symbolgraph']
            : attributes,
      })
    }
    if (symbol.pathComponents.length === 2 && /^[A-Za-z]\w*$/.test(name)) {
      if (
        symbol.kind.identifier === 'swift.property' &&
        eventClassTypes.has(`${module}.${owner}`)
      ) {
        const property = /\bvar [A-Za-z]\w*: ([A-Za-z]\w*\??) \{ get/.exec(declaration)
        const rawType = property?.[1].replace(/\?$/, '')
        const prefixes: Record<string, string> = {
          String: 'Swift',
          Bool: 'Swift',
          Int: 'Swift',
          Double: 'Swift',
          Float: 'Swift',
          URL: 'Foundation',
        }
        const prefix = rawType && prefixes[rawType]
        if (property && rawType)
          importedCases.push({
            module,
            owner,
            name,
            kind: 'var',
            parameters: [],
            line: 0,
            type: `${prefix ?? module}.${property[1]}`,
            stored: true,
            writable: /\{ get set \}/.test(declaration),
            attributes,
          })
      } else if (module === 'AVKit' && symbol.kind.identifier === 'swift.enum.case') {
        importedCases.push({
          module,
          owner,
          name,
          kind: 'enumCase',
          enumCase: true,
          parameters: [],
          line: 0,
          attributes,
        })
      }
    }
    if (symbol.pathComponents.length !== 2 || !/^[A-Za-z]\w*$/.test(name)) continue
    if (
      symbol.kind.identifier !== 'swift.enum.case' &&
      !(
        symbol.kind.identifier === 'swift.type.property' &&
        /\b(?:static|class) (?:let|var)\b/.test(declaration) &&
        declaration.includes(`: ${owner}`)
      )
    )
      continue
    importedCases.push({
      module,
      owner,
      name,
      kind: 'static',
      parameters: [],
      type: `${module}.${owner}`,
      line: 0,
      attributes,
    })
  }
}
importedCases.sort((a, b) => {
  const left = `${a.module}.${a.owner}.${a.name}`
  const right = `${b.module}.${b.owner}.${b.name}`
  return left < right ? -1 : left > right ? 1 : 0
})
const controls = [
  ...curatedControls,
  ...deriveViews(
    inventory,
    MINIMUM_IOS,
    new Set(
      [
        ...curatedControls.map((control) => control.name),
        ...components.map((component) => component.publicName),
        ...containerComponents.map((component) => component.publicName),
        ...contentComponents.map((component) => component.publicName),
        ...sheetComponents.map((component) => component.publicName),
        ...popoverComponents.map((component) => component.publicName),
        ...animatorComponents.map((component) => component.publicName),
      ].filter((name) => name !== null),
    ),
  ),
]
const derivedModifiers = deriveModifiers([...inventory, ...importedCases], MAXIMUM_IOS, [
  ...styleFields,
])
const derivedViewSlots = deriveViewSlots(inventory, MAXIMUM_IOS)
const ownerMatches = (d: Declaration, type: string) => {
  const parts = d.owner.split('.')
  const owner = parts[0] === d.module ? parts.slice(1) : parts
  return owner.length <= 2 && (owner.at(-1) === type || owner.join('') === type)
}
const selected: Declaration[] = []
// the hill-climb sets: every SDK view constructor and view modifier the generator
// binds, per module. enum cases and the RoundedRectangle/EdgeInsets/Color helpers are
for (const modifier of derivedModifiers) {
  const declaration = inventory.find(
    (d) =>
      d.kind === 'func' &&
      d.name === (modifier.sdkName ?? modifier.name) &&
      (!modifier.module || d.module === modifier.module) &&
      (modifier.environmentKey
        ? d.parameters.length === 2 &&
          d.parameters[0].type ===
            'Swift.WritableKeyPath<SwiftUICore.EnvironmentValues, V>' &&
          d.parameters[1].type ===
            (modifier.environmentTransform ? '@escaping (inout V) -> Swift.Void' : 'V')
        : modifier.preferenceKey
          ? d.parameters[0]?.type === 'K.Type' &&
            d.requirements?.includes('K : SwiftUICore.PreferenceKey')
          : modifier.namespaceParameter
            ? d.parameters.some(
                (parameter) => parameter.type === 'SwiftUICore.Namespace.ID',
              ) &&
              d.parameters.filter(
                (parameter) =>
                  parameter.type !== 'SwiftUICore.Namespace.ID' &&
                  parameter.defaultValue === undefined,
              ).length === (modifier.arguments?.length ?? 0) &&
              d.parameters
                .filter(
                  (parameter) =>
                    parameter.type !== 'SwiftUICore.Namespace.ID' &&
                    parameter.defaultValue === undefined,
                )
                .every(
                  (parameter, index) =>
                    parameter.label === modifier.arguments?.[index].label &&
                    parameter.type ===
                      (modifier.arguments?.[index].sdkType ??
                        modifier.arguments?.[index].type),
                )
            : modifier.sharedParameter
              ? d.parameters.some(
                  (parameter) =>
                    parameter.type.replace(/\?$/, '') === modifier.sharedParameter?.type,
                ) &&
                d.parameters.filter(
                  (parameter) =>
                    parameter.type.replace(/\?$/, '') !==
                      modifier.sharedParameter?.type &&
                    parameter.defaultValue === undefined,
                ).length === modifier.arguments?.length &&
                d.parameters
                  .filter(
                    (parameter) =>
                      parameter.type.replace(/\?$/, '') !==
                        modifier.sharedParameter?.type &&
                      parameter.defaultValue === undefined,
                  )
                  .every(
                    (parameter, index) =>
                      parameter.label === modifier.arguments?.[index].label &&
                      parameter.type ===
                        (modifier.arguments?.[index].sdkType ??
                          modifier.arguments?.[index].type),
                  )
              : modifier.factoryParameter
                ? d.parameters.some(
                    (parameter) =>
                      parameter.type.replace(/^@escaping /, '') ===
                      `() -> ${modifier.factoryParameter?.returnType}`,
                  ) &&
                  d.parameters.filter(
                    (parameter) =>
                      parameter.type.replace(/^@escaping /, '') !==
                        `() -> ${modifier.factoryParameter?.returnType}` &&
                      parameter.defaultValue === undefined,
                  ).length === modifier.factoryParameter.argumentOffset &&
                  d.parameters
                    .filter(
                      (parameter) =>
                        parameter.type.replace(/^@escaping /, '') !==
                          `() -> ${modifier.factoryParameter?.returnType}` &&
                        parameter.defaultValue === undefined,
                    )
                    .every(
                      (parameter, index) =>
                        parameter.label === modifier.arguments?.[index].label &&
                        parameter.type ===
                          (modifier.arguments?.[index].sdkType ??
                            modifier.arguments?.[index].type),
                    )
                : modifier.fixedParameter
                  ? d.parameters.some(
                      (parameter) => parameter.type === modifier.fixedParameter?.type,
                    ) &&
                    d.parameters.filter(
                      (parameter) =>
                        parameter.type !== modifier.fixedParameter?.type &&
                        parameter.defaultValue === undefined,
                    ).length === modifier.arguments?.length &&
                    d.parameters
                      .filter(
                        (parameter) =>
                          parameter.type !== modifier.fixedParameter?.type &&
                          parameter.defaultValue === undefined,
                      )
                      .every(
                        (parameter, index) =>
                          parameter.label === modifier.arguments?.[index].label &&
                          parameter.type ===
                            (modifier.arguments?.[index].sdkType ??
                              modifier.arguments?.[index].type),
                      )
                  : modifier.constructorParameter
                    ? d.parameters.length === 1 &&
                      d.parameters[0].label === modifier.constructorParameter.label &&
                      d.requirements?.some((requirement) =>
                        requirement.startsWith(`${d.parameters[0].type} : `),
                      )
                    : modifier.sessionRequest
                      ? d.parameters.at(-1)?.type === modifier.type &&
                        d.parameters
                          .slice(0, -1)
                          .every((parameter) => parameter.defaultValue !== undefined)
                      : modifier.pickerSelection
                        ? d.parameters[0]?.type === 'SwiftUICore.Binding<Swift.Bool>' &&
                          d.parameters[1]?.type === 'SwiftUICore.Text?' &&
                          /^SwiftUICore\.Binding<([A-Za-z_]\w*)\?>$/.test(
                            d.parameters[2]?.type ?? '',
                          ) &&
                          d.requirements?.some((requirement) =>
                            requirement.startsWith(
                              `${/^SwiftUICore\.Binding<([A-Za-z_]\w*)\?>$/.exec(d.parameters[2].type)?.[1]} : `,
                            ),
                          )
                        : modifier.transferSelection
                          ? d.parameters[0]?.type === 'SwiftUICore.Binding<Swift.Bool>' &&
                            d.parameters[1]?.type ===
                              `SwiftUICore.Binding<${modifier.transferSelection.itemType}?>` &&
                            d.parameters
                              .slice(2)
                              .every((parameter) => parameter.defaultValue !== undefined)
                          : modifier.kind === 'equatableKey'
                            ? d.parameters.length === 0 &&
                              d.requirements?.includes('Self : Swift.Equatable') &&
                              d.type === modifier.type
                            : modifier.kind === 'phaseAnimation'
                              ? d.parameters.length === 3 &&
                                d.parameters[0].type === modifier.type &&
                                d.parameters[1].type ===
                                  '@escaping (SwiftUICore.PlaceholderContentView<Self>, Phase) -> some View'
                              : modifier.kind === 'keyframeAnimation'
                                ? d.parameters.length === 4 &&
                                  d.parameters[0].type === modifier.type &&
                                  d.parameters[1].label === 'repeating' &&
                                  d.parameters[3].type ===
                                    '@escaping (Value) -> some Keyframes<Value>'
                                : modifier.kind === 'seedKeyframeAnimation'
                                  ? d.parameters.length === 2 &&
                                    d.parameters[0].label === 'trigger' &&
                                    d.parameters[0].type === 'some Equatable' &&
                                    d.parameters[1].label === 'keyframes' &&
                                    d.parameters[1].type.startsWith(
                                      `@escaping (${modifier.type}) -> some Keyframes<`,
                                    )
                                  : modifier.kind === 'registeredValue'
                                    ? modifier.registeredCallbackType
                                      ? d.parameters.length === 1 &&
                                        d.parameters[0].type.replace(
                                          '@_Concurrency.MainActor',
                                          '@MainActor',
                                        ) === modifier.registeredCallbackType &&
                                        d.parameters[0].label ===
                                          modifier.registeredCallbackLabel
                                      : modifier.registeredFactory === 'layoutValue'
                                        ? d.parameters.length === 2 &&
                                          d.parameters[0].label === 'key' &&
                                          d.parameters[0].type === 'K.Type' &&
                                          d.parameters[1].label === 'value' &&
                                          d.parameters[1].type === 'K.Value' &&
                                          d.requirements?.includes(
                                            'K : SwiftUICore.LayoutValueKey',
                                          )
                                        : modifier.registeredFactory === 'containerValue'
                                          ? d.parameters.length === 2 &&
                                            d.parameters[0].type ===
                                              'Swift.WritableKeyPath<SwiftUICore.ContainerValues, V>' &&
                                            d.parameters[1].type === 'V'
                                          : modifier.registeredFactory ===
                                              'accessibilityAction'
                                            ? d.parameters.length === 2 &&
                                              d.parameters[0].label === 'named' &&
                                              d.parameters[0].type ===
                                                'SwiftUICore.Text' &&
                                              d.parameters[1].label === 'intent' &&
                                              d.parameters[1].type === 'I' &&
                                              d.requirements?.includes(
                                                'I : AppIntents.AppIntent',
                                              )
                                            : modifier.registeredFactory ===
                                                'onAppIntentExecution'
                                              ? d.parameters.length === 2 &&
                                                d.parameters[0].label === '_' &&
                                                d.parameters[0].type === 'I.Type' &&
                                                d.parameters[0].defaultValue ===
                                                  'I.self' &&
                                                d.parameters[1].label === 'perform' &&
                                                d.parameters[1].type ===
                                                  '@escaping @_Concurrency.MainActor (I) -> Swift.Void' &&
                                                d.requirements?.includes(
                                                  'I : AppIntents.TargetContentProvidingIntent',
                                                )
                                              : modifier.registeredFactory ===
                                                  'reorderContainer'
                                                ? d.parameters.length === 3 &&
                                                  d.parameters[0].label === 'for' &&
                                                  d.parameters[0].type === 'Item.Type' &&
                                                  d.parameters[1].type === 'Swift.Bool' &&
                                                  d.parameters[2].type ===
                                                    '@escaping (_ difference: SwiftUI.ReorderDifference<Item.ID, SwiftUI.ReorderableSingleCollectionIdentifier>) -> ()' &&
                                                  d.requirements?.includes(
                                                    'Item : Swift.Identifiable',
                                                  ) &&
                                                  d.requirements?.includes(
                                                    'Item.ID : Swift.Sendable',
                                                  )
                                                : modifier.registeredFactory ===
                                                    'mapFeatureSelectionContent'
                                                  ? d.parameters.length === 1 &&
                                                    d.parameters[0].label === 'content' &&
                                                    d.parameters[0].type ===
                                                      '@escaping (_MapKit_SwiftUI.MapFeature) -> some MapContent'
                                                  : modifier.registeredFactory ===
                                                      'transactionTask'
                                                    ? d.parameters.length === 2 &&
                                                      d.parameters[0].type ===
                                                        '_SecureElementCredential_SwiftUI.CredentialTransaction.Configuration?' &&
                                                      d.parameters[1].type ===
                                                        '@escaping (_ transaction: _SecureElementCredential_SwiftUI.CredentialTransaction) async -> Swift.Void'
                                                    : d.parameters.length === 1 &&
                                                      d.parameters[0].type ===
                                                        modifier.type &&
                                                      d.parameters[0].label === '_'
                                    : modifier.textSelection
                                      ? d.parameters.length === 1 &&
                                        d.parameters[0].type === modifier.type
                                      : modifier.zeroArgument
                                        ? d.parameters.every(
                                            (parameter) =>
                                              parameter.defaultValue !== undefined,
                                          )
                                        : modifier.kind === 'record'
                                          ? (d.parameters.length ===
                                            modifier.arguments?.length
                                              ? d.parameters
                                              : d.parameters.filter(
                                                  (parameter) =>
                                                    parameter.defaultValue === undefined,
                                                )
                                            ).length === modifier.arguments?.length &&
                                            (d.parameters.length ===
                                            modifier.arguments?.length
                                              ? d.parameters
                                              : d.parameters.filter(
                                                  (parameter) =>
                                                    parameter.defaultValue === undefined,
                                                )
                                            ).every(
                                              (parameter, index) =>
                                                parameter.label ===
                                                  modifier.arguments?.[index].label &&
                                                parameter.type ===
                                                  (modifier.arguments?.[index].sdkType ??
                                                    modifier.arguments?.[index].type),
                                            )
                                          : d.parameters.some(
                                              (parameter) =>
                                                parameter.type === modifier.type &&
                                                (modifier.label === undefined ||
                                                  parameter.label === modifier.label),
                                            )) &&
      d.owner.split('.').at(-1) === 'View',
  )
  if (!declaration) throw new Error(`lost SDK declaration for ${modifier.name}`)
}
for (const slot of derivedViewSlots) {
  const declaration = inventory.find(
    (d) =>
      d.kind === 'func' &&
      d.module === slot.module &&
      d.owner.split('.').at(-1) === 'View' &&
      d.name === (slot.sdkName ?? slot.name) &&
      (slot.preferenceKey
        ? d.parameters.length === 3 &&
          d.parameters[0].type === 'K.Type' &&
          d.parameters[1].defaultValue !== undefined &&
          d.parameters[2].type === '@escaping (K.Value) -> V' &&
          d.requirements?.includes('K : SwiftUICore.PreferenceKey') &&
          d.requirements?.includes('V : SwiftUICore.View')
        : d.parameters.some(
            (parameter) =>
              parameter.label === slot.label &&
              (slot.directValue
                ? /^([A-Za-z_]\w*)\??$/.test(parameter.type) &&
                  d.requirements?.includes(
                    `${parameter.type.replace(/\?$/, '')} : SwiftUICore.View`,
                  )
                : slot.contentWrapper
                  ? (d.requirements?.some((requirement) =>
                      requirement.startsWith(
                        `${/^(?:@escaping )?\(\) -> ([A-Za-z_]\w*)$/.exec(parameter.type)?.[1]} : `,
                      ),
                    ) ?? false)
                  : slot.closureInputs
                    ? parameter.type ===
                      `@escaping (${slot.closureInputs.join(', ')}) -> some View`
                    : /^(?:@escaping )?\(\) -> some View$/.test(parameter.type) ||
                      (d.requirements?.includes(
                        `${/^(?:@escaping )?\(\) -> ([A-Za-z_]\w*)$/.exec(parameter.type)?.[1]} : SwiftUICore.View`,
                      ) ??
                        false)),
          ) &&
          d.parameters
            .filter(
              (parameter, index) =>
                index !== d.parameters.length - 1 && parameter.defaultValue === undefined,
            )
            .map((parameter) => parameter.type)
            .join('|') ===
            slot.arguments
              .filter((argument) => !argument.defaulted)
              .map((argument) => argument.type)
              .join('|')),
  )
  if (!declaration) throw new Error(`lost SDK declaration for ${slot.name} slot`)
}
const enums: Record<string, Record<string, number>> = Object.fromEntries(
  enumTypes.map((type) => {
    const cases = inventory.filter(
      (d) =>
        ownerMatches(d, type) &&
        d.kind === 'static' &&
        (type.endsWith('Style') ||
          d.type === 'Scale' ||
          d.type?.split('.').at(-1) === type) &&
        present(d) &&
        ios(d) <= MAXIMUM_IOS,
    )
    if (!cases.length) throw new Error(`no SDK cases for ${type}`)
    selected.push(...cases)
    return [type, Object.fromEntries(cases.map((d) => [d.name, ios(d)]))]
  }),
)
const methods = modifiers.map((modifier) => {
  const isStyle = modifier.type.endsWith('Style')
  const method = selectModifier(inventory, {
    name: modifier.name,
    parameters: [
      {
        label: '_',
        type: isStyle
          ? 'S'
          : `${'module' in modifier ? modifier.module : 'SwiftUI'}.${'swiftType' in modifier ? modifier.swiftType : modifier.type}${'optional' in modifier && modifier.optional ? '?' : ''}`,
      },
    ],
    requirements: isStyle ? [`S: SwiftUI.${modifier.type}`] : [],
  })
  selected.push(method)

  return {
    ...modifier,
    ios: ios(method),
    parameters: method.parameters,
    requirements: method.requirements,
  }
})
for (const constructor of [
  ...nodes.map((node) => node.constructor),
  tabConstructor,
  ...controls.flatMap((control) => control.constructors),
]) {
  const declaration = selectConstructor(inventory, constructor)
  selected.push(declaration)
}
for (const control of controls) {
  for (const method of control.methods ?? []) {
    const declaration = selectModifier(inventory, method)
    selected.push(declaration)
  }
}
const header =
  '// generated by bun run generate from the SwiftUI SDK and codegen/catalog.ts.\n// edit the generator or catalog, then regenerate.\n'
const outputs = new Map<string, string>()
emitControls(header, outputs, inventory, styleFields, derivedModifiers, controls)
emitSheet(header, outputs)
emitContainers(header, outputs, styleFields)
emitContainerHosts(header, outputs, inventory, MINIMUM_IOS, MAXIMUM_IOS, [
  ...components,
  ...containerComponents,
  ...contentComponents,
  ...popoverComponents,
])
emitPopover(header, outputs, styleFields)
emitAnimators(header, outputs)
emitStyle(header, outputs, styleFields, derivedModifiers, derivedViewSlots)
for (const method of [
  ...sheetMethods,
  ...popoverMethods,
  ...environmentMethods,
  ...menuMethods,
  ...styleModifiers,
]) {
  selected.push(selectModifier(inventory, method))
}
selected.push(
  selectConstructor(inventory, {
    type: 'RoundedRectangle',
    parameters: [
      { label: 'cornerRadius', type: 'CoreFoundation.CGFloat' },
      { label: 'style', type: 'SwiftUICore.RoundedCornerStyle' },
    ],
  }),
  selectConstructor(inventory, {
    type: 'EdgeInsets',
    parameters: [
      { label: 'top', type: 'CoreFoundation.CGFloat' },
      { label: 'leading', type: 'CoreFoundation.CGFloat' },
      { label: 'bottom', type: 'CoreFoundation.CGFloat' },
      { label: 'trailing', type: 'CoreFoundation.CGFloat' },
    ],
  }),
  selectConstructor(inventory, {
    type: 'Color',
    parameters: [{ label: 'uiColor', type: 'UIKit.UIColor' }],
  }),
)
outputs.set(
  'src/platform/generated/swiftui.ts',
  header +
    Object.entries(enums)
      .map(
        ([name, cases]) =>
          `export type ${name} = ${Object.keys(cases)
            .map((c) => JSON.stringify(c))
            .join(' | ')}`,
      )
      .join('\n') +
    `
export const swiftUIValues = ${JSON.stringify(enums, null, 2)} as const
export function assertSwiftUIValue(
  prop: string,
  type: keyof typeof swiftUIValues,
  value: string,
  iosVersion: number,
) {
  const values: Record<string, number> = swiftUIValues[type]
  if (!Object.hasOwn(values, value))
    throw new Error(
      'Unknown SwiftUI ' + type + ' value ' + JSON.stringify(value) + ' for ' + prop,
    )
  const minimum = values[value]
  if (iosVersion < minimum)
    throw new Error(
      \`\${prop}=\${JSON.stringify(value)} requires iOS \${minimum} or later. Check Number.parseFloat(String(Platform.Version)) >= \${minimum} before passing this value.\`,
    )
}
`,
)
const nativeFields = { parentId: { type: 'string' }, type: { type: 'string' }, ...fields }
let swift =
  header +
  ['SwiftUI', ...frameworks]
    .map((framework) => `${gate(frameworkGroups(framework), `import ${framework}`)}\n`)
    .join('') +
  '\nenum OneNativeGenerated {\n'
// a case list that lives on a nested type spells its Swift return type differently from the
// name the inventory indexes it under.
const swiftTypeNames: Record<string, string> = {
  ImageScale: 'Image.Scale',
  EncodingDisambiguationPolicy: 'PhotosPickerItem.EncodingDisambiguationPolicy',
  BackForwardNavigationGesturesBehavior: 'WebView.BackForwardNavigationGesturesBehavior',
  MagnificationGesturesBehavior: 'WebView.MagnificationGesturesBehavior',
  LinkPreviewBehavior: 'WebView.LinkPreviewBehavior',
  ElementFullscreenBehavior: 'WebView.ElementFullscreenBehavior',
}
// enum parsers for types that only a feature group's framework declares
const typeGroups = (type: string) =>
  /^PhotosPicker/.test(type)
    ? ['photos']
    : /^WebView\./.test(type)
      ? ['web']
      : /^(PayWithApplePay|AddPassToWallet|PK)/.test(type)
        ? ['wallet']
        : []
for (const [type, cases] of Object.entries(enums)) {
  if (type.endsWith('Style')) continue
  const swiftReturnType = swiftTypeNames[type] ?? type
  // an empty string is the SDK's own default, which these express as nil.
  const optional = ['ButtonRole', 'TabRole', 'Edge'].includes(type)
  const minimum = Math.min(...Object.values(cases))
  let parser = ''
  if (minimum > MINIMUM_IOS) parser += `  @available(iOS ${minimum}, *)\n`
  parser += `  static func ${type[0].toLowerCase() + type.slice(1)}(_ value: String) -> ${swiftReturnType}${optional ? '?' : ''} {\n    switch value {\n`
  if (optional) parser += '    case "": return nil\n'
  for (const [name, version] of Object.entries(cases)) {
    parser += `    case "${name}":\n`
    parser +=
      version > Math.max(MINIMUM_IOS, minimum)
        ? `${sdkGuard(version, `      if #available(iOS ${version}, *) { return .${name} }`, '')}\n      preconditionFailure("${type}.${name} requires iOS ${version}")\n`
        : `      return .${name}\n`
  }
  parser += `    default: preconditionFailure("invalid ${type}: \\(value)")\n    }\n  }`
  // a parser for a type only a newer SDK declares cannot compile against an older one.
  swift += `${gate(typeGroups(swiftReturnType), sdkGuard(minimum, parser, ''))}\n`
}
swift += '}\n\nextension View {\n'
for (const method of methods) {
  const groups = frameworkGroups(
    'framework' in method
      ? method.framework
      : 'module' in method
        ? method.module
        : 'SwiftUI',
  )
  if (groups.length) swift += `#if ${groups.map(linkSetCondition).join(' && ')}\n`
  if (method.type.endsWith('Style')) {
    swift += `  @ViewBuilder func oneNative${method.name[0].toUpperCase() + method.name.slice(1)}(_ value: String) -> some View {\n    switch value {\n`
    for (const [name, version] of Object.entries(enums[method.type])) {
      swift += `    case "${name}":\n`
      swift +=
        version > MINIMUM_IOS
          ? `${sdkGuard(version, `      if #available(iOS ${version}, *) { self.${method.name}(.${name}) } else { let _ = preconditionFailure("${method.type}.${name} requires iOS ${version}"); self }`, `      let _ = preconditionFailure("${method.type}.${name} requires iOS ${version}"); self`)}\n`
          : `      self.${method.name}(.${name})\n`
    }
    swift += `    default: let _ = preconditionFailure("invalid ${method.type}: \\(value)"); self\n    }\n  }\n`
    if (groups.length) swift += '#endif\n'
    continue
  }
  const apply = `self.${method.name}(OneNativeGenerated.${method.type[0].toLowerCase() + method.type.slice(1)}(value))`
  swift += `  @ViewBuilder func oneNative${method.name[0].toUpperCase() + method.name.slice(1)}(_ value: String) -> some View {\n`
  if (method.ios > MINIMUM_IOS) {
    swift += `${sdkGuard(method.ios, `    if #available(iOS ${method.ios}, *) {\n      if value.isEmpty { self } else { ${apply} }\n    } else {\n      let _ = precondition(value.isEmpty, "${method.name} requires iOS ${method.ios}")\n      self\n    }`, `    let _ = precondition(value.isEmpty, "${method.name} requires iOS ${method.ios}")\n    self`)}\n`
  } else swift += `    if value.isEmpty { self } else { ${apply} }\n`
  swift += '  }\n'
  if (groups.length) swift += '#endif\n'
}
swift += '}\n'
outputs.set('ios/Generated/OneNativeSwiftUI.swift', swift)
outputs.set(
  'ios/Generated/OneNativeMenuContent.swift',
  header +
    `import SwiftUI

enum OneNativeMenuKind: String {
${nodes.map((node) => `  case ${node.kind}`).join('\n')}
}
struct OneNativeMenuNode: Identifiable {
${Object.entries(nativeFields)
  .map(
    ([name, field]) =>
      `  let ${name}: ${name === 'type' ? 'OneNativeMenuKind' : field.type === 'boolean' ? 'Bool' : field.type === 'boolean[]' ? '[Bool]' : 'String'}`,
  )
  .join('\n')}
  init(_ item: [String: Any]) {
${Object.entries(nativeFields)
  .map(([name, field]) =>
    name === 'type'
      ? '    type = OneNativeMenuKind(rawValue: item["type"] as! String)!'
      : `    ${name} = item["${name}"] as! ${field.type === 'boolean' ? 'Bool' : field.type === 'boolean[]' ? '[Bool]' : 'String'}`,
  )
  .join('\n')}
  }
}
struct OneNativeMenuLabel: View {
  let item: OneNativeMenuNode
  var body: some View {
    if item.systemImage.isEmpty { Text(item.title) }
    else { Label(item.title, systemImage: item.systemImage) }
  }
}
struct OneNativeGeneratedMenuContent: View {
  @ObservedObject var model: OneNativeMenuModel
  let parentId: String
  var body: some View {
    ForEach(model.children[parentId] ?? []) { item in
      if !item.hidden {
        Group {
          switch item.type {
${nodes.map((node) => `          case .${node.kind}:\n            ${node.swift}`).join('\n')}
          }
        }
        .disabled(item.disabled)
        .help(item.help)
        .oneNativeMenuOrder(item.menuOrder)
        .oneNativeMenuActionDismissBehavior(item.menuActionDismissBehavior)
      }
    }
  }
}
`,
)
outputs.set(
  'ios/Generated/OneNativeMenuPayload.h',
  header +
    `#ifdef __cplusplus
#import <React/RCTConversions.h>
#import <react/renderer/components/OneNativeSpec/Props.h>
template <typename Item>
inline bool OneNativeMenuItemsEqual(const std::vector<Item> &a, const std::vector<Item> &b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); i++) {
    if (${Object.keys(nativeFields)
      .map((name) => `a[i].${name} != b[i].${name}`)
      .join(' || ')}) return false;
  }
  return true;
}
template <typename Item>
inline NSArray *OneNativeMenuPayload(const std::vector<Item> &items) {
  NSMutableArray *result = [NSMutableArray new];
  for (const auto &item : items) {
    NSMutableArray *values = [NSMutableArray new];
    for (bool value : item.values) [values addObject:@(value)];
    [result addObject:@{
${Object.entries(nativeFields)
  .map(
    ([name, field]) =>
      `      @"${name}": ${field.type === 'boolean' ? `@(item.${name})` : field.type === 'boolean[]' ? 'values' : `RCTNSStringFromString(item.${name})`}`,
  )
  .join(',\n')}
    }];
  }
  return result;
}
#endif
`,
)
emitMenuHost(header, outputs, inventory, MINIMUM_IOS, MAXIMUM_IOS)
emitNavigationHost(header, outputs, inventory, MINIMUM_IOS, MAXIMUM_IOS)
emitTabViewHost(header, outputs, inventory, MINIMUM_IOS, MAXIMUM_IOS)
emitNativeBatches(header, outputs)
const generated = new Map<string, string>()
for (const [path, source] of outputs) {
  if (!path.startsWith('ios/Generated/')) continue
  let text = path.endsWith('.swift')
    ? source.replaceAll('SwiftUICore.', 'SwiftUI.')
    : source
  const groups = fileGroups(path)
  if (groups.length && text.startsWith(header)) {
    const body = text.slice(header.length)
    text = header + gate(groups, body, path.endsWith('.mm') ? componentStub(body) : '')
  }
  generated.set(path.slice('ios/Generated/'.length), text.trimEnd() + '\n')
}
const current = existsSync(output)
  ? readdirSync(output, { withFileTypes: true }).flatMap((entry) => {
      if (!entry.isFile()) return []
      const text = readFileSync(join(output, entry.name), 'utf8')
      return generated.has(entry.name) || text.startsWith(header)
        ? [[entry.name, text] as const]
        : []
    })
  : []
const existing = new Map(current)
const names = [...new Set([...generated.keys(), ...existing.keys()])].sort()
for (const name of positionals) {
  if (!names.includes(name)) throw new Error(`Unknown generated control file: ${name}`)
}
if (!values.check) mkdirSync(output, { recursive: true })
let changed = 0
for (const name of positionals.length ? new Set(positionals) : names) {
  const text = generated.get(name)
  if (existing.get(name) === text) continue
  changed++
  if (values.check) {
    console.error(
      `${text === undefined ? 'obsolete' : existing.has(name) ? 'stale' : 'missing'}: ${name}`,
    )
  } else if (text === undefined) {
    unlinkSync(join(output, name))
  } else {
    writeFileSync(join(output, name), text)
  }
}
if (values.check && changed > 0) process.exitCode = 1
console.log(
  `${inventory.length} SDK declarations, ${selected.length} mapped symbols, ${generated.size} generated control files; ${changed} ${values.check ? 'with drift' : 'updated'}`,
)
