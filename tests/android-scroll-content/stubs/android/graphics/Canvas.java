package android.graphics;

// keeps the rectangles drawn on it
public class Canvas {
  private final StringBuilder drawn = new StringBuilder();

  public String drawn() { return drawn.toString(); }
  public int save() { return 1; }
  public int saveLayer(float left, float top, float right, float bottom, Paint paint) { return 2; }
  public void restoreToCount(int count) {}
  public boolean clipPath(Path path) { return true; }
  public void drawRect(float left, float top, float right, float bottom, Paint paint) {
    drawn.append(Math.round(left)).append(',').append(Math.round(top)).append(' ')
        .append(Math.round(right)).append(',').append(Math.round(bottom)).append("; ");
  }
}
