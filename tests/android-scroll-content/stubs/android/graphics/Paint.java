package android.graphics;

public class Paint {
  public static final int ANTI_ALIAS_FLAG = 1, DITHER_FLAG = 4;

  public Paint(int flags) {}
  public Shader setShader(Shader shader) { return shader; }
  public PorterDuffXfermode setXfermode(PorterDuffXfermode mode) { return mode; }
}
