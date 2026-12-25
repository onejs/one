package android.view;

import java.util.ArrayList;
import java.util.List;

/** Keeps who waits for a draw, until the window's next one takes them. */
public final class ViewTreeObserver {
  private final List<Runnable> waiting = new ArrayList<>();

  public boolean isAlive() { return true; }
  public void registerFrameCommitCallback(Runnable callback) { waiting.add(callback); }
  public boolean unregisterFrameCommitCallback(Runnable callback) { return waiting.remove(callback); }

  /** The window draws. */
  public void draw() { waiting.clear(); }
}
