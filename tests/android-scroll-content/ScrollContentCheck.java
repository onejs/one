package dev.peach.core;

import android.content.Context;
import android.graphics.Canvas;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ScrollView;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public class ScrollContentCheck {
  private static final int WIDTH = 300, HEIGHT = 200, FADE = 24, OPEN = ViewGroup.LayoutParams.WRAP_CONTENT,
      FILL = ViewGroup.LayoutParams.MATCH_PARENT;
  private static final String TOP = "0,0 300,24", BOTTOM = "0,176 300,200", LEFT = "0,0 24,200", RIGHT = "276,0 300,200";
  private static final Context context = new Context();

  public static void main(String[] args) {
    bothWays();
    oneWay();
    System.out.println("a scroller scrolls as far as css hides, in the views it has, and fades where it hides content");
  }

  private static void bothWays() {
    PeachScrollContent content = content();
    HorizontalScrollView sideways = new HorizontalScrollView(context);
    sideways.addView(content, new FrameLayout.LayoutParams(OPEN, OPEN));
    ScrollView scroll = new ScrollView(context);
    scroll.addView(sideways, new FrameLayout.LayoutParams(FILL, OPEN));
    PeachEdgeFade fade = faded(scroll);

    for (int[] hidden : new int[][] {{0, 0}, {0, 500}, {600, 500}, {600, 0}, {0, 0}}) {
      content.setHidden(hidden[0], hidden[1]);
      String what = "a box that hides " + hidden[0] + " px across and " + hidden[1] + " px down";
      if (!fade.lays()) throw new AssertionError(what + " is not laid out again");
      sideways.scrollTo(0, 0);
      scroll.scrollTo(0, 0);
      expect(what + ", how far it scrolls", hidden[0] + " across, " + hidden[1] + " down",
          sideways.range() + " across, " + scroll.range() + " down");
      expect(what + ", its fades", faded(false, hidden[1] > 0, false, hidden[0] > 0), fade);
      sideways.scrollTo(hidden[0] / 2, 0);
      scroll.scrollTo(0, hidden[1] / 2);
      boolean across = hidden[0] > 0, down = hidden[1] > 0;
      expect(what + ", its fades halfway", faded(down, down, across, across), fade);
      sideways.scrollTo(hidden[0], 0);
      scroll.scrollTo(0, hidden[1]);
      expect(what + ", its fades at the end", faded(down, false, across, false), fade);
    }
    content.setHidden(0, 0);
    if (fade.lays()) throw new AssertionError("content that hides what it hid is laid out again");
  }

  private static void oneWay() {
    PeachScrollContent rows = content();
    ScrollView down = new ScrollView(context);
    down.addView(rows, new FrameLayout.LayoutParams(FILL, OPEN));
    rows.setHidden(0, 500);
    PeachEdgeFade fade = faded(down);
    fade.lays();
    expect("how far a list scrolls", "500", String.valueOf(down.range()));
    expect("a list's fades", faded(false, true, false, false), fade);

    PeachScrollContent columns = content();
    HorizontalScrollView across = new HorizontalScrollView(context);
    across.addView(columns, new FrameLayout.LayoutParams(OPEN, FILL));
    columns.setHidden(600, 0);
    fade = faded(across);
    fade.lays();
    expect("how far a row scrolls", "600", String.valueOf(across.range()));
    expect("a row's fades", faded(false, false, false, true), fade);
  }

  // a square that turns, whose frame reaches past the box, as css lets it without hiding anything
  private static PeachScrollContent content() {
    PeachScrollContent content = new PeachScrollContent(context);
    FrameLayout.LayoutParams frame = new FrameLayout.LayoutParams(WIDTH, HEIGHT);
    frame.leftMargin = 40;
    frame.topMargin = 60;
    content.addView(new View(context), frame);
    return content;
  }

  private static PeachEdgeFade faded(View scroller) {
    PeachEdgeFade fade = new PeachEdgeFade(context);
    // four sizes, four curves and a radius left out, a mask, and no colors
    ByteBuffer record = ByteBuffer.allocate(8 + 14 * Double.BYTES).order(ByteOrder.LITTLE_ENDIAN).putInt(0).putInt(14);
    for (double field : new double[] {FADE, FADE, FADE, FADE, -1, -1, -1, -1, 0, 0, Double.NaN, Double.NaN, Double.NaN, Double.NaN})
      record.putDouble(field);
    fade.configure(new PeachContainerRecord(record.array()));
    fade.addView(scroller, new FrameLayout.LayoutParams(FILL, FILL));
    fade.window(WIDTH, HEIGHT);
    return fade;
  }

  private static String faded(boolean top, boolean bottom, boolean left, boolean right) {
    return ((top ? TOP + "; " : "") + (bottom ? BOTTOM + "; " : "") + (left ? LEFT + "; " : "") + (right ? RIGHT + "; " : ""));
  }

  private static void expect(String what, String expected, PeachEdgeFade fade) {
    Canvas canvas = new Canvas();
    fade.dispatchDraw(canvas);
    expect(what, expected, canvas.drawn());
  }

  private static void expect(String what, String expected, String actual) {
    if (!expected.equals(actual)) throw new AssertionError(what + ": \"" + actual + "\", expected \"" + expected + "\"");
  }
}
