package android.view;

import java.util.ArrayList;

/** A view in the one window of the check. */
public class View {
  // what runs at the next frame's start, in the order it was asked for
  public static final ArrayList<Runnable> callbacks = new ArrayList<>();
  private static final ArrayList<View> asking = new ArrayList<>();
  private static boolean posted;

  public boolean attached = true;
  private boolean dirty;

  public static void reset() {
    callbacks.clear();
    asking.clear();
    posted = false;
  }

  public boolean isAttachedToWindow() { return attached; }

  public void computeScroll() {}

  protected void drawEdges() {}

  public void invalidate() { dirty = true; }

  // the views that ask share one callback. one that asks before it ran is drawn in this very frame, and in no later one
  public void postInvalidateOnAnimation() {
    if (!attached) return;
    asking.add(this);
    if (!posted) callbacks.add(View::answer);
    posted = true;
  }

  private static void answer() {
    posted = false;
    ArrayList<View> views = new ArrayList<>(asking);
    asking.clear();
    for (View view : views) view.invalidate();
  }

  /** Whether the frame's draw records the view anew. */
  public boolean draw() {
    if (!attached || !dirty) return false;
    dirty = false;
    computeScroll();
    drawEdges();
    return true;
  }
}
