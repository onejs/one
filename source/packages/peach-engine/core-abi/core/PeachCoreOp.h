#pragma once

#include "op-code.h"

// native-core.ts calls each op by name; append new ops at the end
#define PEACH_CORE_OPS(X) \
  X(create) \
  X(insert) \
  X(remove) \
  X(release) \
  X(setStyle) \
  X(setCssElement) \
  X(setCssSheet) \
  X(setVector) \
  X(setText) \
  X(setAccessibility) \
  X(setPolyline) \
  X(setImage) \
  X(setScroll) \
  X(setList) \
  X(bindList) \
  X(setParagraph) \
  X(observe) \
  X(addRecognizer) \
  X(setRecognizer) \
  X(removeRecognizer) \
  X(commit) \
  X(abandon) \
  X(decodeUtf8) \
  X(abiVersion) \
  X(extension) \
  X(styleSchema) \
  X(createSurface) \
  X(setDevice) \
  X(setRoot) \
  X(destroySurface) \
  X(begin) \
  X(focus) \
  X(cssState) \
  X(localStorage) \
  X(cssMaskSupports) \
  X(cssAnimate) \
  X(cssAnimation) \
  X(animationTimes) \
  X(nodeFrame) \
  X(nodeContentSize) \
  X(fontZeroAdvance) \
  X(hitTest) \
  X(accessibilityName) \
  X(setFocusClient) \
  X(openDOMLink) \
  X(setScrollOffset) \
  X(setNestedScrollHandler) \
  X(nestedScroll) \
  X(pointer) \
  X(pointers) \
  X(hover) \
  X(drainEventRecords) \
  X(setRecognizerState) \
  X(resourceCreate) \
  X(resourceRelease) \
  X(motion) \
  X(frame) \
  X(font) \
  X(destroy) \
  X(uiMeasure) \
  X(nodeVector) \
  X(focused) \
  X(setFocus) \
  X(cssViewTransition) \
  X(nodeClientRects) \
  X(nodeGeometry) \
  X(resizeBox) \
  X(cssReadState) \
  X(resourceRead) \
  X(mediaMatch) \
  X(scrollIntoView) \
  X(observeIntersection) \
  X(unobserveIntersection) \
  X(readIntersection) \
  X(computedStyle) \
  X(querySelector) \
  X(computedValue) \
  X(wheelResolve) \
  X(domText) \
  X(domRoute) \
  X(nodeBoundingClientRect) \
  X(selection) \
  X(videoState) \
  X(platformValue) \
  X(listItemFrame) \
  X(scrollAnchor) \
  X(uiMeasureLayout) \
  X(normalizeBarColor) \
  X(gestureResponder) \
  X(gestureCurrentResponder) \
  X(gestureClearResponder) \
  X(listPlan) \
  X(sliderParts)

// of the ops above, each host answers these itself from its own surface, storage, url
// launcher or mount view; the core answers every other one (core-abi/core/calls.h)
#define PEACH_HOST_CORE_OPS(X) \
  X(createSurface) \
  X(setDevice) \
  X(destroySurface) \
  X(destroy) \
  X(localStorage) \
  X(openDOMLink) \
  X(wheelResolve) \
  X(cssViewTransition) \
  X(uiMeasure) \
  X(frame)

enum class PeachCoreOp : uint32_t {
#define PEACH_CORE_OP(name) name = peach_op_code(#name),
  PEACH_CORE_OPS(PEACH_CORE_OP)
#undef PEACH_CORE_OP
};

constexpr bool peach_core_op_known(uint32_t code) {
  switch (static_cast<PeachCoreOp>(code)) {
#define PEACH_CORE_OP(name) case PeachCoreOp::name:
    PEACH_CORE_OPS(PEACH_CORE_OP)
#undef PEACH_CORE_OP
    return true;
  }
  return false;
}
