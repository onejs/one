#pragma once
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#include <IOKit/hidsystem/IOLLEvent.h>
#include "../peach_core_focus.h"

struct PeachMacKey {
  const char* code;
  NSString* name = nil;
  unsigned side = 0;
};

static inline PeachMacKey PeachMacKeyFor(unsigned short code) {
  switch (code) {
    case kVK_Command: return {"MetaLeft", @"Meta", NX_DEVICELCMDKEYMASK};
    case kVK_RightCommand: return {"MetaRight", @"Meta", NX_DEVICERCMDKEYMASK};
    case kVK_Shift: return {"ShiftLeft", @"Shift", NX_DEVICELSHIFTKEYMASK};
    case kVK_RightShift: return {"ShiftRight", @"Shift", NX_DEVICERSHIFTKEYMASK};
    case kVK_Control: return {"ControlLeft", @"Control", NX_DEVICELCTLKEYMASK};
    case kVK_RightControl: return {"ControlRight", @"Control", NX_DEVICERCTLKEYMASK};
    case kVK_Option: return {"AltLeft", @"Alt", NX_DEVICELALTKEYMASK};
    case kVK_RightOption: return {"AltRight", @"Alt", NX_DEVICERALTKEYMASK};
    case kVK_CapsLock: return {"CapsLock", @"CapsLock", NSEventModifierFlagCapsLock};
    case kVK_Tab: return {"Tab", @"Tab"};
    case kVK_Return: return {"Enter", @"Enter"};
    case kVK_ANSI_KeypadEnter: return {"NumpadEnter", @"Enter"};
    case kVK_Escape: return {"Escape", @"Escape"};
    case kVK_Space: return {"Space", @" "};
    case kVK_Delete: return {"Backspace", @"Backspace"};
    case kVK_ForwardDelete: return {"Delete", @"Delete"};
    case kVK_LeftArrow: return {"ArrowLeft", @"ArrowLeft"};
    case kVK_RightArrow: return {"ArrowRight", @"ArrowRight"};
    case kVK_UpArrow: return {"ArrowUp", @"ArrowUp"};
    case kVK_DownArrow: return {"ArrowDown", @"ArrowDown"};
    case kVK_Home: return {"Home", @"Home"};
    case kVK_End: return {"End", @"End"};
    case kVK_PageUp: return {"PageUp", @"PageUp"};
    case kVK_PageDown: return {"PageDown", @"PageDown"};
    case kVK_F1: return {"F1", @"F1"};
    case kVK_F2: return {"F2", @"F2"};
    case kVK_F3: return {"F3", @"F3"};
    case kVK_F4: return {"F4", @"F4"};
    case kVK_F5: return {"F5", @"F5"};
    case kVK_F6: return {"F6", @"F6"};
    case kVK_F7: return {"F7", @"F7"};
    case kVK_F8: return {"F8", @"F8"};
    case kVK_F9: return {"F9", @"F9"};
    case kVK_F10: return {"F10", @"F10"};
    case kVK_F11: return {"F11", @"F11"};
    case kVK_F12: return {"F12", @"F12"};
    case kVK_F13: return {"F13", @"F13"};
    case kVK_F14: return {"F14", @"F14"};
    case kVK_F15: return {"F15", @"F15"};
    case kVK_F16: return {"F16", @"F16"};
    case kVK_F17: return {"F17", @"F17"};
    case kVK_F18: return {"F18", @"F18"};
    case kVK_F19: return {"F19", @"F19"};
    case kVK_F20: return {"F20", @"F20"};
    case kVK_JIS_Eisu: return {"Lang2", @"Eisu"};
    case kVK_JIS_Kana: return {"Lang1", @"KanaMode"};
    case kVK_ISO_Section: return {"IntlBackslash"};
    case kVK_JIS_Yen: return {"IntlYen"};
    case kVK_JIS_Underscore: return {"IntlRo"};
    case kVK_JIS_KeypadComma: return {"NumpadComma"};
    case kVK_ANSI_KeypadClear: return {"NumLock", @"Clear"};
    case kVK_ANSI_KeypadDecimal: return {"NumpadDecimal"};
    case kVK_ANSI_KeypadMultiply: return {"NumpadMultiply"};
    case kVK_ANSI_KeypadPlus: return {"NumpadAdd"};
    case kVK_ANSI_KeypadMinus: return {"NumpadSubtract"};
    case kVK_ANSI_KeypadDivide: return {"NumpadDivide"};
    case kVK_ANSI_KeypadEquals: return {"NumpadEqual"};
    case kVK_ANSI_Keypad0: return {"Numpad0"};
    case kVK_ANSI_Keypad1: return {"Numpad1"};
    case kVK_ANSI_Keypad2: return {"Numpad2"};
    case kVK_ANSI_Keypad3: return {"Numpad3"};
    case kVK_ANSI_Keypad4: return {"Numpad4"};
    case kVK_ANSI_Keypad5: return {"Numpad5"};
    case kVK_ANSI_Keypad6: return {"Numpad6"};
    case kVK_ANSI_Keypad7: return {"Numpad7"};
    case kVK_ANSI_Keypad8: return {"Numpad8"};
    case kVK_ANSI_Keypad9: return {"Numpad9"};
    default: break;
  }
  // the layout-independent ansi positions, in hitoolbox virtual key order
  static constexpr const char* ansi[] = {
    "KeyA", "KeyS", "KeyD", "KeyF", "KeyH", "KeyG", "KeyZ", "KeyX", "KeyC", "KeyV",
    "", "KeyB", "KeyQ", "KeyW", "KeyE", "KeyR", "KeyY", "KeyT", "Digit1", "Digit2",
    "Digit3", "Digit4", "Digit6", "Digit5", "Equal", "Digit9", "Digit7", "Minus", "Digit8",
    "Digit0", "BracketRight", "KeyO", "KeyU", "BracketLeft", "KeyI", "KeyP", "", "KeyL",
    "KeyJ", "Quote", "KeyK", "Semicolon", "Backslash", "Comma", "Slash", "KeyN", "KeyM",
    "Period", "", "", "Backquote",
  };
  return {code < sizeof(ansi) / sizeof(*ansi) ? ansi[code] : ""};
}

static inline uint32_t PeachMacKeyModifiers(NSEventModifierFlags flags) {
  return (flags & NSEventModifierFlagShift ? PEACH_KEY_SHIFT : 0) |
    (flags & NSEventModifierFlagControl ? PEACH_KEY_CONTROL : 0) |
    (flags & NSEventModifierFlagOption ? PEACH_KEY_ALT : 0) |
    (flags & NSEventModifierFlagCommand ? PEACH_KEY_META : 0) |
    (flags & NSEventModifierFlagCapsLock ? PEACH_KEY_CAPS_LOCK : 0);
}
