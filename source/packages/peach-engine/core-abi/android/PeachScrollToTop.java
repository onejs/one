package dev.peach.core;

import android.graphics.Rect;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ScrollView;
import java.util.ArrayDeque;

// what a press of the selected tab does to its screen
final class PeachScrollToTop {
  private PeachScrollToTop() {}

  // false where there is nothing to scroll, or its top shows already
  static boolean scroll(View screen) {
    ScrollView view = find(screen, true);
    if (view == null) view = find(screen, false);
    if (view == null || view.getScrollY() <= 0) return false;
    view.smoothScrollTo(view.getScrollX(), 0);
    return true;
  }

  // the outermost scroll view shown that its screen marked, or else that has something to scroll:
  // a row that scrolls sideways is a ScrollView too, and a pager holds the pages beside the shown one
  private static ScrollView find(View screen, boolean marked) {
    ArrayDeque<View> views = new ArrayDeque<>();
    views.add(screen);
    while (!views.isEmpty()) {
      View view = views.remove();
      // tabs inside the screen scroll their own
      if (view.getVisibility() != View.VISIBLE || view instanceof PeachTabs || !(view instanceof ViewGroup)) continue;
      if (view instanceof ScrollView && view.getGlobalVisibleRect(new Rect()) && (marked
          ? view.getParent() instanceof PeachMount.ScrollMarker
          : view.canScrollVertically(-1) || view.canScrollVertically(1)))
        return (ScrollView) view;
      ViewGroup parent = (ViewGroup) view;
      for (int index = 0; index < parent.getChildCount(); index++) views.add(parent.getChildAt(index));
    }
    return null;
  }
}
