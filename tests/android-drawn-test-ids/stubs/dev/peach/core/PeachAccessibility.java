package dev.peach.core;

import android.view.accessibility.AccessibilityNodeInfo;
import java.util.HashMap;
import java.util.Map;

// what the core says of a node, which the check sets
final class PeachAccessibility {
  static final int ELEMENT = 1, GROUP = 256, ACTION_UNHANDLED = Integer.MIN_VALUE;

  static final class Description {
    int flags;
    long[] labels;
    private String label, id;

    String field(int index) { return index == 0 ? label : index == 3 ? id : null; }
  }

  private static final Map<Long, Description> descriptions = new HashMap<>();

  static void describe(long node, String id, String label, int flags) {
    Description description = new Description();
    description.id = id;
    description.label = label;
    description.flags = flags;
    descriptions.put(node, description);
  }

  static Description read(long core, long node) { return descriptions.get(node); }

  static void populate(AccessibilityNodeInfo info, Description description) {
    if (description.label != null) info.setContentDescription(description.label);
    if (description.id != null) info.setViewIdResourceName(description.id);
  }

  static int actionIndex(Description description, int action) { return ACTION_UNHANDLED; }
  static boolean perform(long core, long node, int index) { return false; }
}
