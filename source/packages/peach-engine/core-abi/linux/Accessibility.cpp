#include "Accessibility.h"

#include "../native/DesktopAccessibility.h"
#include "Controls.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>

namespace peach::linux_host {

void Accessibility::attach(GtkFixed* layer, GtkWidget* canvas) {
  layer_ = layer;
  canvas_ = canvas;
}

void Accessibility::detach() {
  for (auto& [_, node] : nodes_) node.remove();
  nodes_.clear();
  relationMasks_.clear();
  layer_ = nullptr;
  canvas_ = nullptr;
}

void Accessibility::Node::remove() {
  g_signal_handlers_disconnect_by_data(widget, this);
  if (auto* parent = gtk_widget_get_parent(widget)) gtk_fixed_remove(GTK_FIXED(parent), widget);
  g_object_unref(widget);
}

void Accessibility::layout(peach_core* core, peach_surface surface, const Controls& controls) {
  struct Placement {
    peach_rect clip;
    double x, y;
    bool hidden;
    GtkFixed* group;
    double groupX, groupY;
    peach_node wrapper = 0;
  };
  struct Layout {
    Accessibility& host;
    peach_core* core;
    const Controls& controls;
    std::unordered_map<peach_node, Placement> parents;
    std::unordered_map<GtkFixed*, GtkWidget*> siblings;
    std::map<peach_node, GtkAccessible*> peers;
    peach::desktop::AccessibilityRelations relations;
  } layout{*this, core, controls, {{PEACH_NODE_NONE, {{0, 0, double(gtk_widget_get_width(canvas_)),
      double(gtk_widget_get_height(canvas_))}, 0, 0, false, layer_, 0, 0}}}, {}, {}, {}};
  for (auto& [_, node] : nodes_) node.placed = false;
  peach_mount_read(core, surface, [](void* user, const peach_mount_node* mount) {
    auto& layout = *static_cast<Layout*>(user);
    auto& host = layout.host;
    const auto parent = layout.parents.at(mount->parent);
    peach_rect frame = mount->frame;
    frame.x += parent.x;
    frame.y += parent.y;
    const double x = std::max(frame.x, parent.clip.x);
    const double y = std::max(frame.y, parent.clip.y);
    const peach_rect bounds{x, y,
        std::min(frame.x + frame.width, parent.clip.x + parent.clip.width) - x,
        std::min(frame.y + frame.height, parent.clip.y + parent.clip.height) - y};
    peach_accessibility_record record{};
    peach_accessibility_read(layout.core, mount->node, &record);
    const auto flags = record.flags;
    const std::string_view semantic = record.semantic_role.len
      ? std::string_view(record.semantic_role.utf8, record.semantic_role.len) : std::string_view{};
    struct Role { std::string_view name; GtkAccessibleRole role; bool group = false; };
    static constexpr Role semanticRoles[] = {
      {"alert", GTK_ACCESSIBLE_ROLE_ALERT, true}, {"alertdialog", GTK_ACCESSIBLE_ROLE_ALERT_DIALOG, true},
      {"cell", GTK_ACCESSIBLE_ROLE_CELL}, {"columnheader", GTK_ACCESSIBLE_ROLE_COLUMN_HEADER},
      {"combobox", GTK_ACCESSIBLE_ROLE_COMBO_BOX}, {"dialog", GTK_ACCESSIBLE_ROLE_DIALOG, true},
      {"grid", GTK_ACCESSIBLE_ROLE_GRID, true}, {"gridcell", GTK_ACCESSIBLE_ROLE_GRID_CELL},
      {"group", GTK_ACCESSIBLE_ROLE_GROUP, true}, {"list", GTK_ACCESSIBLE_ROLE_LIST, true},
      {"listbox", GTK_ACCESSIBLE_ROLE_LIST_BOX, true}, {"listitem", GTK_ACCESSIBLE_ROLE_LIST_ITEM, true},
      {"menu", GTK_ACCESSIBLE_ROLE_MENU, true}, {"menubar", GTK_ACCESSIBLE_ROLE_MENU_BAR, true},
      {"menuitem", GTK_ACCESSIBLE_ROLE_MENU_ITEM}, {"menuitemcheckbox", GTK_ACCESSIBLE_ROLE_MENU_ITEM_CHECKBOX},
      {"menuitemradio", GTK_ACCESSIBLE_ROLE_MENU_ITEM_RADIO}, {"option", GTK_ACCESSIBLE_ROLE_OPTION},
      {"radiogroup", GTK_ACCESSIBLE_ROLE_RADIO_GROUP, true}, {"row", GTK_ACCESSIBLE_ROLE_ROW, true},
      {"rowgroup", GTK_ACCESSIBLE_ROLE_ROW_GROUP, true}, {"rowheader", GTK_ACCESSIBLE_ROLE_ROW_HEADER},
      {"separator", GTK_ACCESSIBLE_ROLE_SEPARATOR}, {"spinbutton", GTK_ACCESSIBLE_ROLE_SPIN_BUTTON},
      {"status", GTK_ACCESSIBLE_ROLE_STATUS, true}, {"table", GTK_ACCESSIBLE_ROLE_TABLE, true},
      {"tablist", GTK_ACCESSIBLE_ROLE_TAB_LIST, true}, {"tabpanel", GTK_ACCESSIBLE_ROLE_TAB_PANEL, true},
      {"textbox", GTK_ACCESSIBLE_ROLE_TEXT_BOX}, {"toolbar", GTK_ACCESSIBLE_ROLE_TOOLBAR, true},
      {"tooltip", GTK_ACCESSIBLE_ROLE_TOOLTIP}, {"tree", GTK_ACCESSIBLE_ROLE_TREE, true},
      {"treegrid", GTK_ACCESSIBLE_ROLE_TREE_GRID, true}, {"treeitem", GTK_ACCESSIBLE_ROLE_TREE_ITEM, true},
    };
    const auto roleMatch = std::find_if(std::begin(semanticRoles), std::end(semanticRoles),
        [&](const auto& entry) { return entry.name == semantic; });
    const bool hidden = parent.hidden || mount->opacity <= 0 || (flags & PEACH_ACCESSIBILITY_HIDDEN);
    auto* native = layout.controls.accessibilityPeer(mount->node);
    const bool element = (flags & PEACH_ACCESSIBILITY_ELEMENT) || record.role || record.label.len ||
        roleMatch != std::end(semanticRoles);
    const bool semanticGroup = roleMatch != std::end(semanticRoles) && roleMatch->group;
    const bool exposesChildren = !element || record.container || semanticGroup ||
        (flags & PEACH_ACCESSIBILITY_EXCLUDED);
    auto& placement = layout.parents.emplace(mount->node, Placement{mount->clips ? bounds : parent.clip,
        frame.x - mount->scroll_x, frame.y - mount->scroll_y, hidden || native || !exposesChildren,
        parent.group, parent.groupX, parent.groupY}).first->second;
    if (hidden || (flags & PEACH_ACCESSIBILITY_EXCLUDED)) return;
    if (!native && !element && mount->kind != PEACH_NODE_TEXT) {
      placement.wrapper = layout.relations.flatten(parent.wrapper, mount->node, record);
      return;
    }
    if (bounds.width <= 0 || bounds.height <= 0) return;
    if (native) {
      layout.peers.emplace(mount->node, GTK_ACCESSIBLE(native));
      return;
    }
    const size_t labelSize = peach_accessibility_label(layout.core, mount->node, nullptr, 0);
    if (!element && labelSize == 0) return;

    static constexpr GtkAccessibleRole roles[] = {
      GTK_ACCESSIBLE_ROLE_LABEL, GTK_ACCESSIBLE_ROLE_BUTTON, GTK_ACCESSIBLE_ROLE_LINK,
      GTK_ACCESSIBLE_ROLE_IMG, GTK_ACCESSIBLE_ROLE_LABEL, GTK_ACCESSIBLE_ROLE_HEADING,
      GTK_ACCESSIBLE_ROLE_SEARCH_BOX, GTK_ACCESSIBLE_ROLE_SLIDER, GTK_ACCESSIBLE_ROLE_SWITCH,
      GTK_ACCESSIBLE_ROLE_BUTTON, GTK_ACCESSIBLE_ROLE_TAB, GTK_ACCESSIBLE_ROLE_LABEL,
      GTK_ACCESSIBLE_ROLE_CHECKBOX, GTK_ACCESSIBLE_ROLE_RADIO, GTK_ACCESSIBLE_ROLE_BUTTON,
      GTK_ACCESSIBLE_ROLE_TAB_LIST, GTK_ACCESSIBLE_ROLE_PROGRESS_BAR,
    };
    const bool activate = flags & PEACH_ACCESSIBILITY_ACTIVATE;
    const bool group = !activate && (record.container || semanticGroup);
    const auto role = roleMatch != std::end(semanticRoles) ? roleMatch->role :
        record.role < G_N_ELEMENTS(roles) && record.role ?
        roles[record.role] : activate ? GTK_ACCESSIBLE_ROLE_BUTTON : GTK_ACCESSIBLE_ROLE_LABEL;
    if (role == GTK_ACCESSIBLE_ROLE_LABEL) layout.relations.text(parent.wrapper, mount->node);
    auto entry = host.nodes_.find(mount->node);
    if (entry != host.nodes_.end() && (entry->second.role != role || entry->second.activate != activate ||
        bool(GTK_IS_FIXED(entry->second.widget)) != group)) {
      entry->second.remove();
      host.nodes_.erase(entry);
      entry = host.nodes_.end();
    }
    if (entry == host.nodes_.end()) {
      auto* widget = GTK_WIDGET(g_object_ref_sink(g_object_new(
          group ? GTK_TYPE_FIXED : activate ? GTK_TYPE_BUTTON : GTK_TYPE_LABEL,
          "accessible-role", role, nullptr)));
      gtk_widget_set_opacity(widget, 0);
      gtk_widget_set_can_target(widget, FALSE);
      gtk_widget_set_focusable(widget, FALSE);
      entry = host.nodes_.emplace(mount->node, Node{layout.core, mount->node, widget, role, true, activate}).first;
      if (activate) g_signal_connect(widget, "clicked", G_CALLBACK(+[](GtkButton*, Node* node) {
        peach_accessibility_perform(node->core, node->node, PEACH_ACCESSIBILITY_ACTION_ACTIVATE);
      }), &entry->second);
    }
    auto& node = entry->second;
    node.placed = true;
    auto* current = gtk_widget_get_parent(node.widget);
    auto* target = GTK_WIDGET(parent.group);
    if (current != target) {
      if (current) gtk_fixed_remove(GTK_FIXED(current), node.widget);
      gtk_fixed_put(parent.group, node.widget, x - parent.groupX, y - parent.groupY);
    }
    auto& previous = layout.siblings[parent.group];
    if (gtk_widget_get_prev_sibling(node.widget) != previous)
      gtk_widget_insert_after(node.widget, target, previous);
    previous = node.widget;
    if (group) {
      placement.group = GTK_FIXED(node.widget);
      placement.groupX = x;
      placement.groupY = y;
    }
    std::string label(labelSize, '\0');
    if (!label.empty()) peach_accessibility_label(layout.core, node.node, label.data(), label.size());
    std::string description(peach_accessibility_description(layout.core, node.node, nullptr, 0), '\0');
    if (!description.empty())
      peach_accessibility_description(layout.core, node.node, description.data(), description.size());
    auto* accessible = GTK_ACCESSIBLE(node.widget);
    layout.peers.emplace(mount->node, accessible);
    gtk_accessible_update_property(accessible, GTK_ACCESSIBLE_PROPERTY_LABEL, label.c_str(),
        GTK_ACCESSIBLE_PROPERTY_DESCRIPTION, description.c_str(), -1);
    gtk_accessible_update_state(accessible, GTK_ACCESSIBLE_STATE_BUSY, bool(flags & PEACH_ACCESSIBILITY_BUSY),
        GTK_ACCESSIBLE_STATE_DISABLED, bool(flags & PEACH_ACCESSIBILITY_DISABLED), -1);
    if (flags & (PEACH_ACCESSIBILITY_CHECKED | PEACH_ACCESSIBILITY_UNCHECKED | PEACH_ACCESSIBILITY_MIXED))
      gtk_accessible_update_state(accessible, GTK_ACCESSIBLE_STATE_CHECKED,
          flags & PEACH_ACCESSIBILITY_MIXED ? GTK_ACCESSIBLE_TRISTATE_MIXED :
          flags & PEACH_ACCESSIBILITY_CHECKED ? GTK_ACCESSIBLE_TRISTATE_TRUE : GTK_ACCESSIBLE_TRISTATE_FALSE, -1);
    else gtk_accessible_reset_state(accessible, GTK_ACCESSIBLE_STATE_CHECKED);
    if (flags & (PEACH_ACCESSIBILITY_EXPANDED | PEACH_ACCESSIBILITY_COLLAPSED))
      gtk_accessible_update_state(accessible, GTK_ACCESSIBLE_STATE_EXPANDED,
          bool(flags & PEACH_ACCESSIBILITY_EXPANDED), -1);
    else gtk_accessible_reset_state(accessible, GTK_ACCESSIBLE_STATE_EXPANDED);
    if (record.selected_state || (flags & PEACH_ACCESSIBILITY_SELECTED))
      gtk_accessible_update_state(accessible, GTK_ACCESSIBLE_STATE_SELECTED, bool(flags & PEACH_ACCESSIBILITY_SELECTED), -1);
    else gtk_accessible_reset_state(accessible, GTK_ACCESSIBLE_STATE_SELECTED);
    if (record.pressed)
      gtk_accessible_update_state(accessible, GTK_ACCESSIBLE_STATE_PRESSED,
          record.pressed == PEACH_ACCESSIBILITY_PRESSED_MIXED ? GTK_ACCESSIBLE_TRISTATE_MIXED :
          record.pressed == PEACH_ACCESSIBILITY_PRESSED_TRUE ? GTK_ACCESSIBLE_TRISTATE_TRUE : GTK_ACCESSIBLE_TRISTATE_FALSE, -1);
    else gtk_accessible_reset_state(accessible, GTK_ACCESSIBLE_STATE_PRESSED);
    const auto state = [&](GtkAccessibleProperty property, uint32_t token) {
      if (token) gtk_accessible_update_property(accessible, property, token == PEACH_ACCESSIBILITY_STATE_TRUE, -1);
      else gtk_accessible_reset_property(accessible, property);
    };
    state(GTK_ACCESSIBLE_PROPERTY_REQUIRED, record.required_state);
    state(GTK_ACCESSIBLE_PROPERTY_READ_ONLY, record.read_only_state);
    state(GTK_ACCESSIBLE_PROPERTY_MULTI_SELECTABLE, record.multiselectable_state);
    if (record.orientation)
      gtk_accessible_update_property(accessible, GTK_ACCESSIBLE_PROPERTY_ORIENTATION,
          record.orientation == PEACH_ACCESSIBILITY_ORIENTATION_VERTICAL ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL, -1);
    else gtk_accessible_reset_property(accessible, GTK_ACCESSIBLE_PROPERTY_ORIENTATION);
    if (record.invalid_state)
      gtk_accessible_update_state(accessible, GTK_ACCESSIBLE_STATE_INVALID,
          record.invalid_state == PEACH_ACCESSIBILITY_STATE_TRUE ? GTK_ACCESSIBLE_INVALID_TRUE : GTK_ACCESSIBLE_INVALID_FALSE, -1);
    else gtk_accessible_reset_state(accessible, GTK_ACCESSIBLE_STATE_INVALID);
    if (record.has_range)
      gtk_accessible_update_property(accessible, GTK_ACCESSIBLE_PROPERTY_VALUE_MIN, record.range[0],
          GTK_ACCESSIBLE_PROPERTY_VALUE_MAX, record.range[1], GTK_ACCESSIBLE_PROPERTY_VALUE_NOW, record.range[2], -1);
    else for (const auto property : {GTK_ACCESSIBLE_PROPERTY_VALUE_MIN, GTK_ACCESSIBLE_PROPERTY_VALUE_MAX,
        GTK_ACCESSIBLE_PROPERTY_VALUE_NOW}) gtk_accessible_reset_property(accessible, property);
    const std::pair<GtkAccessibleRelation, int> positions[] = {
        {GTK_ACCESSIBLE_RELATION_POS_IN_SET, int(record.position_in_set)},
        {GTK_ACCESSIBLE_RELATION_SET_SIZE, record.set_size},
        {GTK_ACCESSIBLE_RELATION_ROW_COUNT, record.row_count},
        {GTK_ACCESSIBLE_RELATION_COL_COUNT, record.column_count},
        {GTK_ACCESSIBLE_RELATION_ROW_INDEX, int(record.row_index)},
        {GTK_ACCESSIBLE_RELATION_COL_INDEX, int(record.column_index)}};
    for (const auto [relation, value] : positions)
      if (value) gtk_accessible_update_relation(accessible, relation, value, -1);
      else gtk_accessible_reset_relation(accessible, relation);
    gtk_widget_set_sensitive(node.widget, !(flags & PEACH_ACCESSIBILITY_DISABLED));
    gtk_widget_set_size_request(node.widget, std::lround(bounds.width), std::lround(bounds.height));
    gtk_fixed_move(parent.group, node.widget, x - parent.groupX, y - parent.groupY);
  }, &layout);
  for (auto entry = nodes_.begin(); entry != nodes_.end();) {
    if (entry->second.placed) {
      ++entry;
      continue;
    }
    entry->second.remove();
    entry = nodes_.erase(entry);
  }
  constexpr std::array<GtkAccessibleRelation, PEACH_ACCESSIBILITY_RELATIONS> relations = {
    GTK_ACCESSIBLE_RELATION_LABELLED_BY, GTK_ACCESSIBLE_RELATION_DESCRIBED_BY,
    GTK_ACCESSIBLE_RELATION_CONTROLS, GTK_ACCESSIBLE_RELATION_ACTIVE_DESCENDANT,
    GTK_ACCESSIBLE_RELATION_OWNS, GTK_ACCESSIBLE_RELATION_ERROR_MESSAGE,
  };
  std::map<peach_node, uint32_t> updated;
  for (const auto& [node, accessible] : layout.peers) {
    peach_accessibility_record record{};
    if (peach_accessibility_read(core, node, &record) != PEACH_OK) continue;
    uint32_t published = 0;
    const auto previous = relationMasks_.find(node);
    const uint32_t old = previous == relationMasks_.end() ? 0 : previous->second;
    for (uint32_t index = 0; index < relations.size(); ++index) {
      const uint32_t bit = 1u << index;
      const auto handles = layout.relations.targets(core, node, record, index);
      if (handles.empty() && !(old & bit)) continue;
      GList* targets = nullptr;
      for (auto handle = handles.rbegin(); handle != handles.rend(); ++handle)
        if (const auto target = layout.peers.find(*handle); target != layout.peers.end())
          targets = g_list_prepend(targets, target->second);
      auto relation = relations[index];
      if (!targets) gtk_accessible_reset_relation(accessible, relation);
      else {
        GValue value{};
        gtk_accessible_relation_init_value(relation, &value);
        if (relation == GTK_ACCESSIBLE_RELATION_ACTIVE_DESCENDANT) g_value_set_object(&value, targets->data);
        else g_value_set_pointer(&value, targets);
        gtk_accessible_update_relation_value(accessible, 1, &relation, &value);
        g_value_unset(&value);
        g_list_free(targets);
        published |= bit;
      }
    }
    if (published) updated.emplace(node, published);
  }
  relationMasks_ = std::move(updated);
}

}  // namespace peach::linux_host
