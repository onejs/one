package android.view;

import java.util.ArrayList;

/** A view in the one window of the check. */
public class View {
  // what runs at the next frame's start, in the order it was asked for
  public static final ArrayList<Runnable> callbacks = new ArrayList<>();

  private boolean dirty;

  public static void reset() { callbacks.clear(); }

  public boolean isAttachedToWindow() { return true; }

  public void computeScroll() {}

  public void invalidate() { dirty = true; }

  /** The frame's draw, which records a view anew only where it was asked to. */
  public void draw() {
    if (!dirty) return;
    dirty = false;
    computeScroll();
  }
}
