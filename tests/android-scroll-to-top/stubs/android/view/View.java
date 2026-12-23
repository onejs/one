package android.view;

import android.graphics.Rect;

public class View {
  public static final int VISIBLE = 0, INVISIBLE = 4;
  public static final int SCREEN = 100;

  ViewGroup parent;
  private int visibility = VISIBLE, left, width = SCREEN;

  public final ViewGroup getParent() { return parent; }
  public int getVisibility() { return visibility; }
  public void setVisibility(int next) { visibility = next; }
  public boolean canScrollVertically(int direction) { return false; }

  // across, in its parent
  public void place(int nextLeft, int nextWidth) {
    left = nextLeft;
    width = nextWidth;
  }

  // an empty view shows nothing, whatever its children do
  public final boolean getGlobalVisibleRect(Rect into) {
    int start = 0;
    for (View view = this; view != null; view = view.parent) start += view.left;
    return width > 0 && start < SCREEN && start + width > 0;
  }
}
