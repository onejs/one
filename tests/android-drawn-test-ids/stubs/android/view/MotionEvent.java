package android.view;

public class MotionEvent {
  public static final int ACTION_HOVER_MOVE = 7, ACTION_HOVER_EXIT = 10;

  private final int action, x, y;

  public MotionEvent(int action, int x, int y) {
    this.action = action;
    this.x = x;
    this.y = y;
  }
  public int getActionMasked() { return action; }
  public float getRawX() { return x; }
  public float getRawY() { return y; }
}
