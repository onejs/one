#pragma once

#include "../../native/core/css/css_host.h"

namespace peach_core_impl {

void cssPlatformFonts(peach_core*, peach_css_platform_font_fn, uint32_t, peach::css::ScaleFont);

#ifndef PEACH_NO_CSS_CASCADE
peach_status cssStageCommitElement(peach_txn*, peach_node, std::span<const uint8_t>, uint32_t offset, uint32_t length);
void cssStyleDestroy(peach_core*);
void cssStyleRetire(peach_core*, int slot);
void cssStyleResetSubtree(peach_core*, int slot);
void cssStyleExcludeRetiringBranch(peach_core*, int slot);
void cssStyleChildren(peach_core*, int slot);
void cssStyleOwner(peach_core*, int slot, int owner, int after);
bool cssTextRequiresRestyle(peach_core*, int slot, std::string_view next);
void cssStyleElement(peach_core*, int slot, std::span<const uint8_t>);
void cssStyleSheet(peach_core*, std::span<const uint8_t>);
bool cssStyleVector(peach_core*, int slot, std::span<const uint8_t>);
bool cssStyleRestyle(peach_core*);
bool cssStyleHasWork(peach_core*);
bool cssStyleFontMetricsChanged(peach_core*);
bool cssStyleAnimating(const peach_core*);
bool cssStyleFrame(peach_core*, double time);
const double* cssStyleHitSlop(peach_core*, int slot);
void cssStyleScrollChanged(peach_core*);
void cssStyleRefresh(peach_core*);
bool cssStyleMeasureContainers(peach_core*);
bool cssStyleMeasureAnchors(peach_core*);
bool cssStyleHasAnchors(const peach_core*);
std::vector<std::pair<int, std::string_view>> cssStyleViewTransitionNames(const peach_core*);
CssSelectionPaint cssStyleSelection(peach_core*, int slot, bool withDefault = true);
CssSelectionPaint cssStyleFieldSelection(peach_core*, int slot);
std::optional<peach::css::Color> cssStyleFieldPlaceholder(peach_core*, int slot);
// moves whenever what a pseudo-element of the page takes can have changed
uint64_t cssStylePseudoRevision(const peach_core*);
bool cssStyleHasPlaceholderRules(const peach_core*);
// names a field of the platform's that shows its ::placeholder color; false while the page has no such node or style
bool cssStyleWatchPlaceholder(peach_core*, int slot);
// the watched fields a restyle reached since the last call, or nothing where the color of any can have changed
std::optional<std::vector<int>> cssStyleTakeRestyledPlaceholders(peach_core*);
bool cssStyleAnchorLayout(peach_core*, int slot, peach_core_style::Authored&);
int cssStyleDocumentViewport(peach_core*);
CssScrollPresentation cssStyleScrollPresentation(peach_core*, int slot);
std::optional<std::array<uint32_t, 2>> cssStyleCanvasSize(peach_core*, int slot);
void cssStylePositionBackground(peach_core*);
void cssStylePointer(peach_core*, int slot, bool active);
bool cssInert(peach_core*, int slot);
// the focused node, -1 for none, as :focus, :focus-visible and :focus-within
void cssStyleFocus(peach_core*, int slot, bool visible);
// whether the node matches :disabled, its own attribute or a disabled fieldset around it
bool cssStyleDisabled(peach_core*, int slot);
// goes up as a node comes to match it or no longer does
uint64_t cssStyleDisabledRevision(peach_core*);
int cssPointerTarget(peach_core*, int slot);
// the node's own touch-action bits, auto for a node without a css element
uint8_t cssStyleTouchAction(peach_core*, int slot);
CssFieldMetrics cssStyleFieldMetrics(peach_core*, int slot);
#else
inline std::string_view cssElementTag(std::span<const uint8_t>) { return {}; }
inline void cssStyleResetSubtree(peach_core*, int) {}
inline bool cssInert(peach_core*, int) { return false; }
inline int cssPointerTarget(peach_core*, int) { return -1; }
inline CssScrollPresentation cssStyleScrollPresentation(peach_core*, int) { return {}; }
inline std::optional<std::array<uint32_t, 2>> cssStyleCanvasSize(peach_core*, int) { return {}; }
#endif
void applyStyleEntries(peach_core*, int slot, std::span<const uint8_t>, bool& layout,
                       bool& transform, bool conservative = false);

}  // namespace peach_core_impl
