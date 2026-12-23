package dev.peach.core;

import android.content.Context;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.util.List;

public class DrawnTestIdsCheck {
  private static final int ELEMENT = 0, TEXT = 1, NAMED = 2;
  private static final long CARD = 10, LABEL = 11, BUTTON = 12, VEIL = 13;

  private static final View host = new View(new Context(), 40, 100);
  private static final PeachDrawnAccessibility drawn =
      new PeachDrawnAccessibility(host, 1, 1, 1, handle -> null);

  public static void main(String[] args) {
    System.load(args[0]);
    PeachAccessibility.describe(CARD, "card", "A card", 0);
    PeachAccessibility.describe(LABEL, null, null, 0);
    PeachAccessibility.describe(BUTTON, "buy", "Buy", PeachAccessibility.ELEMENT);
    PeachAccessibility.describe(VEIL, "veil", null, PeachAccessibility.ELEMENT);
    // a card around a text and a button, and a box painted over them, both boxes there for their test ids
    draw(rows(new double[][] {
        {CARD, 0, 0, 0, 200, 100, NAMED},
        {LABEL, CARD, 10, 10, 90, 30, TEXT},
        {BUTTON, CARD, 10, 50, 90, 90, ELEMENT},
        {VEIL, 0, 0, 40, 200, 100, NAMED},
    }));

    AccessibilityNodeInfo card = only("card");
    expect("the card's place", "40,100 440,300", card.bounds());
    expect("what the card holds", "2", String.valueOf(card.children()));
    expect("what a screen reader hears of the card", "null", String.valueOf(card.getContentDescription()));
    AccessibilityNodeInfo button = only("buy");
    expect("what a screen reader hears of the button", "Buy", String.valueOf(button.getContentDescription()));
    for (AccessibilityNodeInfo node : List.of(card, only("veil")))
      if (node.isScreenReaderFocusable() || node.isFocusable())
        throw new AssertionError("a screen reader stops at a box there for its test id alone");
    if (!button.isScreenReaderFocusable()) throw new AssertionError("a screen reader passes over a button");

    expect("a finger over the button, under a box", "enter " + button.id(), hovered(100, 240));
    expect("a finger over the card alone", "exit " + button.id(), hovered(430, 110));
    if (drawn.hover(new MotionEvent(MotionEvent.ACTION_HOVER_MOVE, 430, 110)))
      throw new AssertionError("a screen reader takes a finger over a box there for its test id alone");
    System.out.println("a drawn box is found by its test id, and a screen reader passes over it");
  }

  private static long[] rows(double[][] nodes) {
    long[] rows = new long[nodes.length * 7];
    int at = 0;
    for (double[] node : nodes)
      for (int word = 0; word < 7; word++)
        rows[at++] = word >= 2 && word < 6 ? Double.doubleToLongBits(node[word]) : (long) node[word];
    return rows;
  }

  // as a test finds a node: by its id, anywhere below the scroller
  private static AccessibilityNodeInfo only(String id) {
    AccessibilityNodeInfo found = null;
    java.util.ArrayDeque<Integer> left = new java.util.ArrayDeque<>(List.of(AccessibilityNodeProvider.HOST_VIEW_ID));
    while (!left.isEmpty()) {
      AccessibilityNodeInfo node = drawn.createAccessibilityNodeInfo(left.remove());
      if (id.equals(node.getViewIdResourceName())) {
        if (found != null) throw new AssertionError("two nodes named " + id);
        found = node;
      }
      left.addAll(node.childIds());
    }
    if (found == null) throw new AssertionError("no node named " + id);
    return found;
  }

  private static String hovered(int x, int y) {
    host.events.clear();
    drawn.hover(new MotionEvent(MotionEvent.ACTION_HOVER_MOVE, x, y));
    StringBuilder heard = new StringBuilder();
    for (AccessibilityEvent event : host.events)
      heard.append(event.type == AccessibilityEvent.TYPE_VIEW_HOVER_ENTER ? "enter " : "exit ").append(event.source);
    return heard.toString();
  }

  private static void expect(String what, String expected, String actual) {
    if (!expected.equals(actual)) throw new AssertionError(what + ": " + actual + ", expected " + expected);
  }

  private static native void draw(long[] rows);
}
