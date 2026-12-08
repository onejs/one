#pragma once

#include "../peach_core.h"
#include "../peach_core_list.h"
#include "list.h"

#include <cstddef>
#include <cstdint>

namespace peach::scene_list {

using EventSink = void (*)(const peach_event& event);
using StyleSink = void (*)(int slot, const peach_style_entry* entries, size_t count);
void setEventSink(EventSink sink);
void setStyleSink(StyleSink sink);
void setReducedMotion(bool reduced);

peach_status validate(const uint8_t* bytes, size_t len);
void apply(int slot, const uint8_t* bytes, size_t len);
void bind(int slot, uint32_t index);
bool followingEnd(peach_node scroll);
void transition(int slot, uint32_t flags, const uint8_t* bytes, size_t length);
uint32_t boundIndex(int slot);
void retire(int slot);
bool hasAny();
void clearAll();
bool place();
bool measured();
void present();
bool hasAnyPresentation();
peach::list::Presentation presentation(int slot);
void importPresentation(int slot, const peach_list_presentation* row);
void onScrollPhase(int scrollSlot, peach_scroll_phase phase);
bool onScrollMoved(int scrollSlot, double vx, double vy);
bool pending();
double nextTrim();
void frame(double frameTime);
bool rowPlan(peach_node listNode, uint32_t sequence, peach_list_plan& out);
// scroll receives the scroll view that owns the list's rows
peach_status readItem(peach_node listNode, uint32_t index, peach_list_item_record* out,
                      peach_node* scroll = nullptr);
peach_status readRow(peach_node rowNode, peach_list_row_record* out);
void startSeek(int slot, double velocity);
bool advanceSeek(int slot, double time, double interval, double end, double& position);
void stopSeek(int slot);
bool scrollNeedsRefill(peach_node scrollNode);
bool subtreeAwaitingRows(int ancestorSlot);
bool scrollJoinsEnd(peach_node scrollNode, double rest, double travel);

}  // namespace peach::scene_list
