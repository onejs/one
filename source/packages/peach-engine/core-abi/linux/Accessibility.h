#pragma once

#include "../peach_core_mount.h"

#include <gtk/gtk.h>

#include <map>

namespace peach::linux_host {

class Controls;

class Accessibility {
 public:
  void attach(GtkFixed* layer, GtkWidget* canvas);
  void detach();
  void layout(peach_core* core, peach_surface surface, const Controls& controls);

 private:
  struct Node {
    void remove();

    peach_core* core;
    peach_node node;
    GtkWidget* widget;
    GtkAccessibleRole role;
    bool placed;
    bool activate;
  };

  GtkFixed* layer_ = nullptr;
  GtkWidget* canvas_ = nullptr;
  std::map<peach_node, Node> nodes_;
  std::map<peach_node, uint32_t> relationMasks_;
};

}  // namespace peach::linux_host
