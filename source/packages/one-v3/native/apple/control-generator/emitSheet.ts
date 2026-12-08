export const sheetMethods = [
  {
    name: 'sheet',
    parameters: [
      { label: 'isPresented', type: 'SwiftUICore.Binding<Swift.Bool>' },
      { label: 'onDismiss', type: '(() -> Swift.Void)?' },
      { label: 'content', type: '@escaping () -> Content' },
    ],
    requirements: ['Content: SwiftUICore.View'],
  },
  {
    // the same presentation with a different chrome: no detents, no drag indicator, and it
    // covers the screen. everything else, down to the presented slot, is the sheet's.
    name: 'fullScreenCover',
    parameters: [
      { label: 'isPresented', type: 'SwiftUICore.Binding<Swift.Bool>' },
      { label: 'onDismiss', type: '(() -> Swift.Void)?' },
      { label: 'content', type: '@escaping () -> Content' },
    ],
    requirements: ['Content: SwiftUICore.View'],
  },
  {
    name: 'presentationDetents',
    parameters: [{ label: '_', type: 'Swift.Set<SwiftUI.PresentationDetent>' }],
    requirements: [],
  },
  {
    name: 'presentationDetents',
    parameters: [
      { label: '_', type: 'Swift.Set<SwiftUI.PresentationDetent>' },
      { label: 'selection', type: 'SwiftUICore.Binding<SwiftUI.PresentationDetent>' },
    ],
    requirements: [],
  },
  {
    name: 'presentationBackground',
    parameters: [{ label: '_', type: 'S' }],
    requirements: ['S : SwiftUICore.ShapeStyle'],
  },
  {
    name: 'presentationBackgroundInteraction',
    parameters: [{ label: '_', type: 'SwiftUI.PresentationBackgroundInteraction' }],
    requirements: [],
  },
  {
    name: 'presentationContentInteraction',
    parameters: [{ label: '_', type: 'SwiftUI.PresentationContentInteraction' }],
    requirements: [],
  },
  {
    name: 'presentationSizing',
    parameters: [{ label: '_', type: 'some PresentationSizing' }],
    requirements: [],
  },
  {
    name: 'interactiveDismissDisabled',
    parameters: [{ label: '_', type: 'Swift.Bool' }],
    requirements: [],
  },
]
export const sheetComponents = [
  {
    name: 'OneNativeSheet',
    publicName: 'Sheet',
    props: {
      isPresented: 'boolean',
      acknowledgedEvent: 'Int32',
      revision: 'Int32',
      detents: 'ReadonlyArray<NativeSheetDetent>',
      selectedDetentType: 'string',
      selectedDetentValue: 'Double',
      acknowledgedDetentEvent: 'Int32',
      detentRevision: 'Int32',
      interactiveDismissDisabled: 'boolean',
      presentationDragIndicator: 'string',
      presentationBackground: 'ColorValue',
      presentationCornerRadius: 'Double',
      presentationBackgroundInteraction: 'string',
      presentationBackgroundInteractionDetentType: 'string',
      presentationBackgroundInteractionDetentValue: 'Double',
      presentationContentInteraction: 'string',
      presentationSizing: 'string',
      // 'sheet' or 'fullScreenCover'; Swift.Sheet and Swift.FullScreenCover are one
      // component because only the presenting modifier differs.
      presentation: 'string',
      // internal adapter appearance, without extending Swift.Sheet's public props.
      colorScheme: 'string',
    },
    events: {
      onNativeSheetIsPresentedChange: {
        isPresented: 'boolean',
        eventCount: 'Int32',
        revision: 'Int32',
      },
      onNativeSheetDismiss: { revision: 'Int32' },
      onNativeSheetDetentChange: {
        type: 'string',
        value: 'Double',
        eventCount: 'Int32',
        revision: 'Int32',
      },
    },
    enumProps: { presentationDragIndicator: 'Visibility' },
    controlled: { value: 'isPresented', event: 'onNativeSheetIsPresentedChange' },
    layout: { kind: 'presentation' },
    slots: [
      {
        name: 'content',
        content: 'OneNativeSheetContent',
        cardinality: 'one',
        layout: 'presented',
      },
    ],
    interfaceOnly: false,
  },
  {
    name: 'OneNativeSheetContent',
    publicName: null,
    props: {},
    events: {},
    layout: { kind: 'container' },
    slots: [
      {
        name: 'content',
        content: 'react-native',
        cardinality: 'many',
        layout: 'swiftui-proposal-to-yoga',
        origin: 'local',
      },
    ],
    interfaceOnly: true,
  },
] as const

// the sheet view configure selector in order: Swift label to the spec prop that
// fills it and the exact spec type the fixed model reads. the first label is
// `_`, so Fabric calls configure:.... the order and types are the
// cross-language contract; the model reads the same params.
export const sheetConfigureArgs = [
  { label: '_', prop: 'isPresented', type: 'boolean' },
  { label: 'acknowledgedEvent', prop: 'acknowledgedEvent', type: 'Int32' },
  { label: 'revision', prop: 'revision', type: 'Int32' },
  { label: 'selectedDetentType', prop: 'selectedDetentType', type: 'string' },
  { label: 'selectedDetentValue', prop: 'selectedDetentValue', type: 'Double' },
  { label: 'acknowledgedDetentEvent', prop: 'acknowledgedDetentEvent', type: 'Int32' },
  { label: 'detentRevision', prop: 'detentRevision', type: 'Int32' },
  {
    label: 'interactiveDismissDisabled',
    prop: 'interactiveDismissDisabled',
    type: 'boolean',
  },
  {
    label: 'presentationDragIndicator',
    prop: 'presentationDragIndicator',
    type: 'string',
  },
  { label: 'presentationBackground', prop: 'presentationBackground', type: 'ColorValue' },
  { label: 'presentationCornerRadius', prop: 'presentationCornerRadius', type: 'Double' },
  {
    label: 'presentationBackgroundInteraction',
    prop: 'presentationBackgroundInteraction',
    type: 'string',
  },
  {
    label: 'presentationBackgroundInteractionDetentType',
    prop: 'presentationBackgroundInteractionDetentType',
    type: 'string',
  },
  {
    label: 'presentationBackgroundInteractionDetentValue',
    prop: 'presentationBackgroundInteractionDetentValue',
    type: 'Double',
  },
  {
    label: 'presentationContentInteraction',
    prop: 'presentationContentInteraction',
    type: 'string',
  },
  { label: 'presentationSizing', prop: 'presentationSizing', type: 'string' },
  { label: 'presentation', prop: 'presentation', type: 'string' },
  { label: 'colorScheme', prop: 'colorScheme', type: 'string' },
] as const

type SheetSpec = {
  name: string
  props: Record<string, string>
  events: Record<string, Record<string, string>>
}

const objcArgumentOf = (prop: string, type: string) => {
  if (type === 'string') return `RCTNSStringFromString(next.${prop})`
  if (type === 'ColorValue')
    return `next.${prop} ? RCTUIColorFromSharedColor(next.${prop}) : nil`
  if (type === 'boolean' || type === 'Int32' || type === 'Double') return `next.${prop}`
  throw new Error(
    `OneNativeSheet host: ${prop} carries ${type}, which configure cannot take`,
  )
}

// the spec surface the sheet's Fabric glue fills: the configure selector's props and
// types, and the events the hand-written OneNativeSheetView sends.
function validateSheetHost() {
  const fail = (message: string): never => {
    throw new Error(`OneNativeSheet host: ${message}`)
  }
  const sheet = sheetComponents.find((component) => component.name === 'OneNativeSheet')
  if (!sheet) fail('sheetComponents names no OneNativeSheet')
  for (const { prop, type } of sheetConfigureArgs) {
    if (!(prop in sheet!.props)) fail(`configure prop ${prop} is not in the spec`)
    if (sheet!.props[prop] !== type)
      fail(
        `configure prop ${prop} carries ${sheet!.props[prop]}, not the ${type} the model reads`,
      )
  }
  if (sheet!.props.detents !== 'ReadonlyArray<NativeSheetDetent>')
    fail(`detents crosses as ${sheet!.props.detents}, not a NativeSheetDetent array`)
  const events: Record<string, Record<string, string>> = {
    onNativeSheetIsPresentedChange: {
      isPresented: 'boolean',
      eventCount: 'Int32',
      revision: 'Int32',
    },
    onNativeSheetDismiss: { revision: 'Int32' },
    onNativeSheetDetentChange: {
      type: 'string',
      value: 'Double',
      eventCount: 'Int32',
      revision: 'Int32',
    },
  }
  for (const [event, fields] of Object.entries(events)) {
    const declared = sheet!.events[event] ?? fail(`event ${event} is not in the spec`)
    if (JSON.stringify(declared) !== JSON.stringify(fields))
      fail(`${event} must carry ${Object.keys(fields).join(', ')}`)
  }
  if (!sheetComponents.some((component) => component.name === 'OneNativeSheetContent'))
    fail('sheetComponents names no OneNativeSheetContent')
}

export function emitSheet(header: string, outputs: Map<string, string>) {
  validateSheetHost()
  const sheet: SheetSpec = sheetComponents.find(
    (component) => component.name === 'OneNativeSheet',
  )!
  const configureCall = sheetConfigureArgs
    .map(({ label, prop }, index) => {
      const value = objcArgumentOf(prop, sheet.props[prop])
      return index === 0 ? `configure:${value}` : `${label}:${value}`
    })
    .join('\n')
  for (const component of sheetComponents) {
    const usesColor = Object.values(component.props).includes('ColorValue')
    outputs.set(
      `src/platform/specs/${component.name}NativeComponent.ts`,
      header +
        `import type { ${usesColor ? 'ColorValue, ' : ''}ViewProps } from 'react-native'
import type { DirectEventHandler, Int32, Double } from 'react-native/Libraries/Types/CodegenTypes'
import codegenNativeComponent from 'react-native/Libraries/Utilities/codegenNativeComponent'
${component.name === 'OneNativeSheet' ? 'type NativeSheetDetent = Readonly<{ type: string; value: Double }>' : ''}
interface NativeProps extends ViewProps {
${Object.entries(component.props)
  .map(([key, type]) => `  ${key}${key === 'presentationBackground' ? '?' : ''}: ${type}`)
  .join('\n')}
${Object.entries(component.events)
  .map(
    ([key, fields]) =>
      `  ${key}?: DirectEventHandler<Readonly<{ ${Object.entries(fields)
        .map(([key, type]) => `${key}: ${type}`)
        .join('; ')} }>>`,
  )
  .join('\n')}
}
export default codegenNativeComponent<NativeProps>('${component.name}'${component.interfaceOnly ? ', { interfaceOnly: true }' : ''})
`,
    )
  }
  outputs.set(
    'src/platform/generated/sheetTypes.ts',
    header +
      `import type { ReactNode } from 'react'
import type { ColorValue, ViewProps } from 'react-native'
import type { PresentationContentInteraction, Visibility } from './swiftui'
export type PresentationDetent = 'medium' | 'large' | { fraction: number } | { height: number }
export type PresentationBackgroundInteraction =
  | 'automatic'
  | 'enabled'
  | 'disabled'
  | { enabledUpThrough: PresentationDetent }
export type PresentationSizing = 'automatic' | 'fitted' | 'form' | 'page'
export interface SheetProps extends ViewProps {
  isPresented: boolean
  onIsPresentedChange: (value: boolean) => void
  onDismiss?: () => void
  revision?: number
  presentationDetents?: readonly PresentationDetent[]
  selectedDetent?: PresentationDetent
  onSelectedDetentChange?: (detent: PresentationDetent) => void
  detentRevision?: number
  presentationDragIndicator?: Visibility
  interactiveDismissDisabled?: boolean
  presentationBackground?: ColorValue
  presentationBackgroundInteraction?: PresentationBackgroundInteraction
  presentationContentInteraction?: PresentationContentInteraction
  presentationSizing?: PresentationSizing
  children: ReactNode
}
// a full screen cover has no detents and no drag indicator, so it takes neither. it is
// dismissed from React, or from a control the presented content supplies.
export interface FullScreenCoverProps extends ViewProps {
  isPresented: boolean
  onIsPresentedChange: (value: boolean) => void
  onDismiss?: () => void
  revision?: number
  children: ReactNode
}
`,
  )
  outputs.set(
    'ios/Generated/OneNativeSheetComponentView.h',
    `${header}#ifdef __cplusplus
#import <React/RCTViewComponentView.h>
@interface OneNativeSheetComponentView : RCTViewComponentView
@end
@interface OneNativeSheetContentComponentView : RCTViewComponentView
- (void)updateNativeFrame:(CGRect)frame;
- (void)setMeasuredHeightCallback:(void (^)(CGFloat height))callback;
@end
#endif
`,
  )
  const [configureFirst, ...configureRest] = configureCall.split('\n')
  outputs.set(
    'ios/Generated/OneNativeSheetComponentView.mm',
    `${header}#import "OneNativeSheetComponentView.h"
#import <React/RCTView.h>
#import "One-Swift.h"
#import "OneNativeSheetContentShadowNode.h"
#import <React/RCTSurfaceTouchHandler.h>
#import <React/RCTConversions.h>
#import <react/renderer/components/OneNativeSpec/ComponentDescriptors.h>
#import <react/renderer/components/OneNativeSpec/EventEmitters.h>
#include <cmath>
using namespace facebook::react;

@implementation OneNativeSheetComponentView { OneNativeSheetView *_sheet; BOOL _detentsDirty; }
+ (ComponentDescriptorProvider)componentDescriptorProvider { return concreteComponentDescriptorProvider<OneNativeSheetComponentDescriptor>(); }
- (instancetype)initWithFrame:(CGRect)frame {
  if (self = [super initWithFrame:frame]) {
    _props = std::make_shared<const OneNativeSheetProps>();
    _detentsDirty = YES;
    _sheet = [OneNativeSheetView new]; self.contentView = _sheet;
    __weak OneNativeSheetComponentView *weakSelf = self;
    _sheet.onChange = ^(BOOL value, NSInteger eventCount, NSInteger revision) {
      OneNativeSheetComponentView *strongSelf = weakSelf;
      if (!strongSelf || !strongSelf->_eventEmitter) return;
      auto emitter = std::static_pointer_cast<const OneNativeSheetEventEmitter>(strongSelf->_eventEmitter);
      emitter->onNativeSheetIsPresentedChange({.isPresented = (bool)value, .eventCount = (int)eventCount, .revision = (int)revision});
    };
    _sheet.onDismiss = ^(NSInteger revision) {
      OneNativeSheetComponentView *strongSelf = weakSelf;
      if (!strongSelf || !strongSelf->_eventEmitter) return;
      auto emitter = std::static_pointer_cast<const OneNativeSheetEventEmitter>(strongSelf->_eventEmitter);
      emitter->onNativeSheetDismiss({.revision = (int)revision});
    };
    _sheet.onDetentChange = ^(NSString *type, double value, NSInteger eventCount, NSInteger revision) {
      OneNativeSheetComponentView *strongSelf = weakSelf;
      if (!strongSelf || !strongSelf->_eventEmitter) return;
      auto emitter = std::static_pointer_cast<const OneNativeSheetEventEmitter>(strongSelf->_eventEmitter);
      emitter->onNativeSheetDetentChange({
        .type = std::string(type.UTF8String), .value = value,
        .eventCount = (int)eventCount, .revision = (int)revision
      });
    };
  }
  return self;
}
- (void)mountChildComponentView:(UIView<RCTComponentViewProtocol> *)child index:(NSInteger)index {
  OneNativeSheetContentComponentView *content = (OneNativeSheetContentComponentView *)child;
  __weak OneNativeSheetContentComponentView *weakContent = content;
  __weak OneNativeSheetView *weakSheet = _sheet;
  [content setMeasuredHeightCallback:^(CGFloat height) { [weakSheet setMeasuredHeight:height]; }];
  [_sheet mountContent:child onLayout:^(CGRect frame) { [weakContent updateNativeFrame:frame]; }];
}
- (void)unmountChildComponentView:(UIView<RCTComponentViewProtocol> *)child index:(NSInteger)index {
  [(OneNativeSheetContentComponentView *)child setMeasuredHeightCallback:nil];
  [_sheet unmountContent:child];
}
- (void)updateProps:(Props::Shared const &)props oldProps:(Props::Shared const &)oldProps {
  const auto &next = *std::static_pointer_cast<const OneNativeSheetProps>(props);
  const auto &previous = *std::static_pointer_cast<const OneNativeSheetProps>(_props);
  bool changed = _detentsDirty || next.detents.size() != previous.detents.size();
  if (!changed) for (size_t i = 0; i < next.detents.size(); i++) {
    if (next.detents[i].type != previous.detents[i].type || next.detents[i].value != previous.detents[i].value) { changed = true; break; }
  }
  if (changed) {
    NSMutableArray *detents = [NSMutableArray new];
    for (const auto &detent : next.detents) [detents addObject:@{@"type": RCTNSStringFromString(detent.type), @"value": @(detent.value)}];
    [_sheet setDetents:detents];
    _detentsDirty = NO;
  }
  [_sheet ${configureFirst}
${configureRest.map((line) => `    ${line}`).join('\n')}];
  [super updateProps:props oldProps:oldProps];
}
- (void)prepareForRecycle { [super prepareForRecycle]; [_sheet reset]; _detentsDirty = YES; }
@end

@implementation OneNativeSheetContentComponentView {
  OneNativeSheetContentShadowNode::ConcreteState::Shared _slotState;
  RCTSurfaceTouchHandler *_touchHandler;
  void (^_measuredHeightCallback)(CGFloat);
}
+ (ComponentDescriptorProvider)componentDescriptorProvider { return concreteComponentDescriptorProvider<OneNativeSheetContentComponentDescriptor>(); }
- (instancetype)initWithFrame:(CGRect)frame {
  if (self = [super initWithFrame:frame]) {
    _props = std::make_shared<const OneNativeSheetContentProps>();
    // presentation leaves the RN surface, as it does for React Native's Modal.
    _touchHandler = [RCTSurfaceTouchHandler new]; [_touchHandler attachToView:self];
  }
  return self;
}
- (void)updateState:(State::Shared const &)state oldState:(State::Shared const &)oldState {
  _slotState = std::static_pointer_cast<const OneNativeSheetContentShadowNode::ConcreteState>(state);
  [self reportMeasuredHeight];
}
- (void)setMeasuredHeightCallback:(void (^)(CGFloat))callback {
  _measuredHeightCallback = [callback copy];
  [self reportMeasuredHeight];
}
// the shadow node measures the children's layout, since flattening can remove the
// authored root from the mounted views. an empty layout reports zero, which unsets it.
- (void)reportMeasuredHeight {
  if (!_measuredHeightCallback || !_slotState) return;
  const auto height = _slotState->getData().content.height;
  if (std::isfinite(height) && height >= 0) _measuredHeightCallback(height);
}
- (void)updateNativeFrame:(CGRect)frame {
  if (!_slotState || !std::isfinite(frame.size.width) || !std::isfinite(frame.size.height)) return;
  const auto &old = _slotState->getData();
  const facebook::react::Size size{(Float)frame.size.width, (Float)frame.size.height};
  if (old.measured && old.size == size) return;
  OneNativeSlotState state = old; state.size = size; state.measured = true;
  _slotState->updateState(std::move(state));
}
- (void)updateLayoutMetrics:(LayoutMetrics const &)layoutMetrics oldLayoutMetrics:(LayoutMetrics const &)oldLayoutMetrics {
  [super updateLayoutMetrics:layoutMetrics oldLayoutMetrics:oldLayoutMetrics];
  self.frame = (CGRect){CGPointZero, self.bounds.size};
}
- (void)prepareForRecycle {
  [super prepareForRecycle];
  _touchHandler.enabled = NO; _touchHandler.enabled = YES; _slotState.reset(); _measuredHeightCallback = nil;
}
@end
`,
  )
  outputs.set(
    'cpp/OneNativeSheetContentShadowNode.h',
    `${header}#pragma once
#ifdef __cplusplus
#include <react/renderer/components/OneNativeSpec/EventEmitters.h>
#include <react/renderer/components/OneNativeSpec/Props.h>
#include "OneNativeSlotShadowNode.h"
namespace facebook::react {
extern const char OneNativeSheetContentComponentName[];
using OneNativeSheetContentShadowNode = OneNativePresentedSlotShadowNode<OneNativeSheetContentComponentName, OneNativeSheetContentProps, OneNativeSheetContentEventEmitter>;
using OneNativeSheetContentComponentDescriptor = OneNativeSlotComponentDescriptor<OneNativeSheetContentShadowNode>;
}
#endif
`,
  )
  outputs.set(
    'cpp/OneNativeSheetContentShadowNode.cpp',
    `${header}#include "OneNativeSheetContentShadowNode.h"

namespace facebook::react {
extern const char OneNativeSheetContentComponentName[] = "OneNativeSheetContent";
}
`,
  )
}
