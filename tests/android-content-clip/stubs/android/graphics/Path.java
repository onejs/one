package android.graphics;

// a path that is a rectangle
public class Path {
  final float left, top, right, bottom;

  public Path(float left, float top, float right, float bottom) {
    this.left = left;
    this.top = top;
    this.right = right;
    this.bottom = bottom;
  }
}
