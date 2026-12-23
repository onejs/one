package dev.peach.core;

import android.graphics.Canvas;
import android.graphics.Path;
import android.view.View;

public class ContentClipCheck {
  private static final int WIDTH = 300, HEIGHT = 200;
  private static final String WHOLE = "0,0 300,200", PADDING_BOX = "6,8 290,188";

  public static void main(String[] args) {
    PeachBackground bordered = new PeachBackground(new Path(6, 8, 290, 188));
    for (int[] scroll : new int[][] {{0, 0}, {0, 408}, {250, 0}, {37, 1200}}) {
      View view = new View(scroll[0], scroll[1]);
      PeachContentClip clip = new PeachContentClip(view);
      String at = " scrolled by " + scroll[0] + "," + scroll[1];
      expect("a box without a background" + at, WHOLE, shown(view, clip));
      clip.follow(new PeachBackground(null));
      expect("a box without a border" + at, WHOLE, shown(view, clip));
      clip.follow(bordered);
      expect("a bordered box" + at, PADDING_BOX, shown(view, clip));
      clip.follow(null);
      expect("a box that lost its background" + at, WHOLE, shown(view, clip));
    }

    View view = new View(0, 0);
    PeachContentClip clip = new PeachContentClip(view);
    clip.follow(bordered);
    clip.follow(bordered);
    if (view.invalidated != 1) throw new AssertionError("a new border draws its box " + view.invalidated + " times, expected once");
    System.out.println("a bordered box clips its children to its padding box wherever they are scrolled");
  }

  // where the window shows the view's children. Android moves the canvas by the scroll before the view draws them
  private static String shown(View view, PeachContentClip clip) {
    Canvas canvas = new Canvas(WIDTH, HEIGHT);
    canvas.save();
    canvas.translate(-view.getScrollX(), -view.getScrollY());
    String origin = canvas.origin();
    int before = clip.apply(canvas);
    expect("where the children draw", origin, canvas.origin());
    String shown = canvas.clip();
    canvas.restoreToCount(before);
    expect("the canvas after the children", WHOLE + " from " + origin, canvas.clip() + " from " + canvas.origin());
    return shown;
  }

  private static void expect(String what, String expected, String actual) {
    if (!expected.equals(actual)) throw new AssertionError(what + ": " + actual + ", expected " + expected);
  }
}
