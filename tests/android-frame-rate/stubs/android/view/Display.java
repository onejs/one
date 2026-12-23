package android.view;

// runs in the first of its modes
public class Display {
  public record Mode(int width, int height, float rate) {
    public int getPhysicalWidth() { return width; }
    public int getPhysicalHeight() { return height; }
    public float getRefreshRate() { return rate; }
  }

  private final Mode[] modes;
  private int reads;

  public Display(Mode... modes) { this.modes = modes; }
  public Mode getMode() { return modes[0]; }
  public Mode[] getSupportedModes() {
    reads++;
    return modes.clone();
  }
  public final int reads() { return reads; }
}
