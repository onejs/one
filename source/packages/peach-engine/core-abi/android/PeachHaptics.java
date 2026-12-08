package dev.peach.core;

import android.view.HapticFeedbackConstants;
import android.view.View;
import androidx.core.view.ViewCompat;

final class PeachHaptics {
  private PeachHaptics() {}

  static void perform(View view, String style) {
    ViewCompat.performHapticFeedback(view, feedbackConstant(style));
  }

  private static int feedbackConstant(String style) {
    switch (style) {
      case "selection":
      case "segment-tick":
        return HapticFeedbackConstants.SEGMENT_TICK;
      case "light":
      case "soft":
      case "keyboard-tap":
      case "keyboard-press":
        return HapticFeedbackConstants.KEYBOARD_TAP;
      case "medium":
      case "rigid":
      case "virtual-key":
        return HapticFeedbackConstants.VIRTUAL_KEY;
      case "heavy":
      case "long-press":
        return HapticFeedbackConstants.LONG_PRESS;
      case "clock-tick": return HapticFeedbackConstants.CLOCK_TICK;
      case "confirm": return HapticFeedbackConstants.CONFIRM;
      case "context-click": return HapticFeedbackConstants.CONTEXT_CLICK;
      case "drag-start": return HapticFeedbackConstants.DRAG_START;
      case "gesture-end": return HapticFeedbackConstants.GESTURE_END;
      case "gesture-start": return HapticFeedbackConstants.GESTURE_START;
      case "keyboard-release": return HapticFeedbackConstants.KEYBOARD_RELEASE;
      case "reject": return HapticFeedbackConstants.REJECT;
      case "segment-frequent-tick": return HapticFeedbackConstants.SEGMENT_FREQUENT_TICK;
      case "text-handle-move": return HapticFeedbackConstants.TEXT_HANDLE_MOVE;
      case "toggle-off": return HapticFeedbackConstants.TOGGLE_OFF;
      case "toggle-on": return HapticFeedbackConstants.TOGGLE_ON;
      case "virtual-key-release": return HapticFeedbackConstants.VIRTUAL_KEY_RELEASE;
      default: return HapticFeedbackConstants.NO_HAPTICS;
    }
  }
}
