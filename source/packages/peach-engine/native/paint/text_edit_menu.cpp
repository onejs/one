#include "text_edit_menu.h"

// the items UIKit's text edit menu offers, as UITextField and UITextView answer
// canPerformAction: and UITextContextMenuInteraction builds the selection
// menu (native iOS 27 simulator).
namespace peach_text_input {
std::vector<EditMenuItem> editMenuItems(uint32_t facts) {
  using enum EditMenuAction;
  const auto has = [&](EditMenuFact fact) { return (facts & fact) != 0; };
  const bool editable = has(kMenuEditable), paste_ready = editable && has(kMenuClipboard);
  std::vector<EditMenuItem> items;
  if (has(kMenuSelected) && has(kMenuIOS) && !has(kMenuSecure)) {
    // the bar shows Cut, Copy, Paste, AutoFill and Look Up before its page
    // button; the full menu shelves the edit actions above AutoFill, the
    // lookup section and Share
    const bool expand = has(kMenuExpanded);
    if (editable) items.push_back({cut, 0, expand, expand});
    items.push_back({copy, 0, expand, expand});
    if (paste_ready) items.push_back({paste, 0, expand, expand});
    if (expand) {
      if (editable) items.push_back({autoFill, 1, true, false, true});
      for (const auto action : {lookUp, translate, searchWeb}) items.push_back({action, 2, true});
      items.push_back({share, 3, true});
      return items;
    }
    if (editable) items.push_back({autoFill});
    items.push_back({lookUp});
    // a read-only selection has room for Translate in the bar
    if (!editable) items.push_back({translate});
    items.push_back({more, 0, true});
  } else if (has(kMenuSelected)) {
    if (editable) items.push_back({cut});
    if (!has(kMenuIOS) || !has(kMenuSecure)) items.push_back({copy});
    if (paste_ready) items.push_back({paste});
    if (has(kMenuPartial)) items.push_back({selectAll});
  } else {
    // a caret offers Select and Select All over text, and Paste into an
    // editable field when the pasteboard has strings
    if (has(kMenuHasText)) {
      items.push_back({selectWord});
      items.push_back({selectAll});
    }
    if (paste_ready) items.push_back({paste});
  }
  return items;
}
}  // namespace peach_text_input
