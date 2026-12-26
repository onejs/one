#pragma once

#include "peach_core.h"
#include "input/scroll_geometry.h"
#include "services/service_value.h"

#include <array>
#include <vector>
struct peach_chrome_config;

namespace peach::one_safe_area {

void markDirty(peach_surface surface = 0);
void onDevice(const peach_device& device);
void onDeviceChrome(const peach_chrome_config& chrome);
const std::array<double, 4>& systemCornerRadii();
void onKeyboardFrame(bool visible, double height);
void beforeLayout();
bool afterLayoutPass();
void finishLayoutPass();
void flushDeferredReleases();
void onRetireNode(peach_node node);
// the safe area outside the navigation body and the bar overlap within it
void setBarInset(peach_node view, double overlap, std::array<double, 4> reserved = {}, double leading = 0);
// top, bottom, left, right outside the body and the full safe-area band including bar overlap
struct NavigationBodyBand {
  std::array<double, 4> reserved{};
  std::array<double, 4> band{};
};
NavigationBodyBand navigationBodyBand(peach_node view);
double navigationScrollTopInset(peach_node scroll);
double navigationScrollBottomInset(peach_node scroll, bool adjusts = true);
std::array<double, 4> scrollInsets(const peach_device& device, const peach_rect& frame,
                                   peach::scroll::InsetBehavior behavior, bool scrollable,
                                   double topBar, double bottomBar);
uint64_t navigationBarInsetRevision();
// the height a controller's bars cover at the bottom of a view laid out under
// them, excluding descendants of excludedSubtree; 0 removes it
void setBottomBarInset(peach_node view, double bottom,
                       peach_node excludedSubtree = PEACH_NODE_NONE);
// a view that ignores container bottom safe area stops ancestor bottom bar
// insets from propagating into providers beneath it
void setIgnoresBottomBarInset(peach_node view, bool ignores);
// a stack's routes, whose views report their own safe area once their host lays
// them out in a window; a provider at or under a route that has not reported
// delivers nothing, as a screen outside a window reports nothing on iOS
void setHostedRoutes(peach_node stack, std::vector<peach_node> routes);
void onDestroySurface(peach_surface surface);
void onReset();
void setDeliveryFrozen(bool frozen);
bool hasPendingInitialMetrics(peach_node root);
void drainNotifications(peach::services::Value& out);

void setReactProvider(peach_node node, bool listen);
void clearReactProviders();
void setReactCornerRadius(double radius);
void finishReactLayout(peach_node root);
peach::services::Value reactWindowConstants(const peach_device& device, double cornerRadius);

peach_status values(peach_core* core, peach_node node, uint64_t out[8]);
peach_status registerProvider(peach_core* core, peach_node node, bool notify,
                              bool notifyAttachment);

}  // namespace peach::one_safe_area

extern "C" uint32_t peach_one_safe_area_host_update(
    uint32_t nodeLo, uint32_t nodeHi, double insetTop, double insetRight, double insetBottom,
    double insetLeft, double frameX, double frameY, double frameWidth, double frameHeight);
