#pragma once

#include "SystemHeaders.h"

#include <UIAutomation.h>
#include <winrt/Microsoft.UI.Content.h>

#include "../peach_core_mount.h"

#include <memory>

namespace peach::windows_host {

class Controls;
struct AccessibilityTree;

class Accessibility {
 public:
  void attach(peach_core*, HWND, const winrt::Microsoft::UI::Content::ContentIsland&,
      const Controls&);
  void update(peach_surface, double scale);
  void close();

 private:
  std::shared_ptr<AccessibilityTree> tree_;
  winrt::event_token providerRequested_{};
};

}  // namespace peach::windows_host
