package android.view;

import java.util.ArrayList;
import java.util.List;

public class ViewTreeObserver {
  public interface OnPreDrawListener { boolean onPreDraw(); }

  private final List<OnPreDrawListener> listeners = new ArrayList<>();

  public void addOnPreDrawListener(OnPreDrawListener listener) { listeners.add(listener); }
  public void removeOnPreDrawListener(OnPreDrawListener listener) { listeners.remove(listener); }

  // true when a listener keeps the window from drawing
  final boolean dispatchOnPreDraw() {
    boolean cancelled = false;
    for (OnPreDrawListener listener : new ArrayList<>(listeners)) cancelled |= !listener.onPreDraw();
    return cancelled;
  }
}
