package android.view;

public class View {
  public int invalidated;
  private final int scrollX, scrollY;

  public View(int scrollX, int scrollY) {
    this.scrollX = scrollX;
    this.scrollY = scrollY;
  }
  public final int getScrollX() { return scrollX; }
  public final int getScrollY() { return scrollY; }
  public void invalidate() { invalidated++; }
}
