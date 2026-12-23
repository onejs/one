package android.graphics;

import java.util.ArrayDeque;
import java.util.Deque;

// a window's canvas, which keeps its clip in the window's pixels as it moves
public class Canvas {
  private record State(float x, float y, float left, float top, float right, float bottom) {}

  private final Deque<State> saved = new ArrayDeque<>();
  private State state;

  public Canvas(int width, int height) { state = new State(0, 0, 0, 0, width, height); }

  public int save() {
    saved.push(state);
    return saved.size();
  }
  public void restoreToCount(int count) {
    while (saved.size() >= count) state = saved.pop();
  }
  public void translate(float x, float y) {
    state = new State(state.x + x, state.y + y, state.left, state.top, state.right, state.bottom);
  }
  public boolean clipPath(Path path) {
    state = new State(state.x, state.y,
        Math.max(state.left, path.left + state.x), Math.max(state.top, path.top + state.y),
        Math.min(state.right, path.right + state.x), Math.min(state.bottom, path.bottom + state.y));
    return true;
  }

  public String clip() {
    return Math.round(state.left) + "," + Math.round(state.top) + " " + Math.round(state.right) + "," + Math.round(state.bottom);
  }
  public String origin() { return Math.round(state.x) + "," + Math.round(state.y); }
}
