#pragma once

#include "peach_core.h"
#include "services/service_value.h"
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

extern "C" const uint8_t* peach_one_host_call(peach_core* core, peach_surface surface,
                                             uint32_t op, const uint8_t* framedArgs);

namespace peach::one_host_calls {

enum Op : uint32_t {
  kDrainNotifications = 0,
  kSafeAreaValues = 1,
  kSafeAreaRegister = 2,
  kMarkdownPrefetch = 3,
  kMarkdownUpdate = 5,
  kMarkdownTask = 6,
  kMarkdownRelease = 7,
  kScrollInsetAdjustment = 8,
  kVirtualView = 9,
  kMeasureGeometry = 10,
  kMeasureRequest = 11,
  kResolveColor = 12,
  kScrollTo = 13,
  kScrollFlash = 14,
  kListItemFrame = 15,
  kPresentAppleAlert = 16,
  kListPlan = 17,
  kMeasureLayout = 18,
  kScrollListToIndex = 19,
  kLayerShader = 20,
  kLayerShaderUniforms = 21,
  kLayerShaderBind = 22,
  kLayerShaderEffect = 23,
  kGestureScrollFind = 24,
  kGestureScrollOffset = 25,
  kGestureScrollHold = 26,
  kGestureScrollRelease = 27,
  kConfigureAndroidStack = 28,
  kPresentationBack = 29,
};

enum class NotificationKind : uint8_t {
  kSafeAreaAttachment = 0,
  kSafeAreaInsets = 1,
  kScrollInsets = 2,
  kVirtualView = 3,
  kMeasure = 4,
  kAppleAlertResult = 5,
  // a container node's event, delivered to the guest as peachContainerEvent
  kContainerEvent = 6,
  kReleaseImage = 7,
};

void releaseImage(peach_resource resource);
// a container event the guest receives as peachContainerEvent
void containerEvent(peach_surface surface, peach_node node, std::string event,
                    peach::services::Value payload);
void completeAppleAlert(peach_surface surface, uint64_t requestId, uint32_t buttonIndex,
                        std::string key, std::vector<std::string> fields);
void finishLayoutPass();
std::optional<std::array<double, 4>> semanticColor(std::string_view name, bool dark);
void onScrollMoved(peach_node scroll);
void observeReservedRegions(peach_surface surface, peach_node node);
void removeReservedRegionsObserver(peach_node node);
peach_node softTopScrollWithin(peach_node body);
// whether a scroll view asked for the soft style on its bottom edge
bool softBottomEdge(peach_node scroll);
// whether a shown One stack route inside body asks for a soft edge
enum class RouteEdge : uint32_t { Top = 1, Bottom = 2 };
void setRouteScrollEdges(peach_node node, uint32_t softEdges);
bool softRouteWithin(peach_node body, RouteEdge edge);
// whether a node shows, painted inside body
bool shownWithin(peach_node node, peach_node body);
void onDeviceChanged(peach_surface surface);
using ScrollReportDetach = void (*)(void*, peach_node);
peach_node attachScrollReport(peach_node node, void* user, ScrollReportDetach detach);
void onRetireNode(peach_node node);
void onDestroySurface(peach_surface surface);
void onReset();

}  // namespace peach::one_host_calls
