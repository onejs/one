package dev.peach.core;

import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ScrollView;

public class ScrollToTopCheck {
  private static final int RANGE = 2000, SCROLLED = 900;

  public static void main(String[] args) {
    ScrollView list = list(SCROLLED);
    expect("the page is the list", box(list), list, true);

    list = list(SCROLLED);
    expect("a header above the list", box(box(new View()), box(list)), list, true);

    list = list(SCROLLED);
    ScrollView nested = list(SCROLLED);
    ((ViewGroup) list.getChildAt(0)).addView(nested);
    expect("a list inside the list", box(list), list, true);
    if (nested.getScrollY() != SCROLLED) throw new AssertionError("a press scrolls a list inside the screen's own");

    list = list(SCROLLED);
    expect("a list above a deeper one", box(list, box(box(list(SCROLLED)))), list, true);

    list = list(SCROLLED);
    ScrollView marked = list(SCROLLED);
    PeachMount.ScrollMarker marker = new PeachMount.ScrollMarker();
    marker.addView(marked);
    expect("a marked list under another", box(list, box(box(marker))), marked, true);

    list = list(SCROLLED);
    expect("a row that scrolls sideways above the list", box(scroll(0, 0), box(list)), list, true);

    ScrollView hidden = list(SCROLLED);
    hidden.setVisibility(View.INVISIBLE);
    list = list(SCROLLED);
    expect("a hidden list before the shown one", box(hidden, box(list)), list, true);

    ScrollView beside = list(SCROLLED);
    ViewGroup before = box(beside);
    before.place(-View.SCREEN, View.SCREEN);
    list = list(SCROLLED);
    expect("a list on the page before the shown one", box(before, box(list)), list, true);
    if (beside.getScrollY() != SCROLLED) throw new AssertionError("a press scrolls the list of a page beside the shown one");

    list = list(SCROLLED);
    ViewGroup empty = box(list);
    empty.place(0, 0);
    expect("a list that fills the screen from an empty box", box(empty), list, true);

    expect("a list at its top", box(list(0)), null, false);
    expect("a page without a list", box(box(new View())), null, false);

    PeachTabs tabs = new PeachTabs();
    list = list(SCROLLED);
    tabs.addView(list);
    expect("a list in tabs inside the screen", box(tabs), null, false);
    if (list.getScrollY() != SCROLLED) throw new AssertionError("a press scrolls the list of tabs inside the screen");
    System.out.println("A press of the selected tab takes its screen's list to the top");
  }

  private static void expect(String what, View screen, ScrollView list, boolean scrolled) {
    if (PeachScrollToTop.scroll(screen) != scrolled)
      throw new AssertionError(what + ": the press says it " + (scrolled ? "scrolled nothing" : "scrolled"));
    if (list != null && list.getScrollY() != 0) throw new AssertionError(what + ": the list stays at " + list.getScrollY());
  }

  private static ScrollView list(int y) { return scroll(RANGE, y); }

  private static ScrollView scroll(int range, int y) {
    ScrollView view = new ScrollView(range, y);
    view.addView(box(new View()));
    return view;
  }

  private static ViewGroup box(View... children) {
    FrameLayout box = new FrameLayout();
    for (View child : children) box.addView(child);
    return box;
  }
}
