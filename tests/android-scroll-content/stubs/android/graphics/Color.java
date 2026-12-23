package android.graphics;

public class Color {
  public static final int BLACK = 0xff000000;

  public static int alpha(int color) { return color >>> 24; }
}
