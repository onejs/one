package android.widget;

// a scroll glides to its end at once
public class ScrollView extends FrameLayout {
  private final int range;
  private int y;

  public ScrollView(int range, int y) {
    this.range = range;
    this.y = y;
  }

  public int getScrollX() { return 0; }
  public int getScrollY() { return y; }
  public void smoothScrollTo(int x, int next) { y = next; }
  @Override public boolean canScrollVertically(int direction) { return direction < 0 ? y > 0 : y < range; }
}
