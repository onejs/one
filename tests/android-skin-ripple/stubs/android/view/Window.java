package android.view;

import java.util.ArrayList;
import java.util.List;
import java.util.function.Supplier;

// one window: its traversal lays the views out and draws them, unless a listener keeps it from that
public class Window {
  private static final class Copy {
    final Runnable answer;
    int wait;

    Copy(Runnable answer, int wait) {
      this.answer = answer;
      this.wait = wait;
    }
  }

  // vsyncs until a copy is there
  public static int copyVsyncs;
  public boolean hasSurface = true, focused = true;
  // what the last draw left on the screen
  public char shown;
  final ViewTreeObserver observer = new ViewTreeObserver();
  boolean dirty = true;
  private final ViewGroup root;
  private final Supplier<Character> picture;
  private final List<Copy> copies = new ArrayList<>();

  // picture says what the views as they stand look like
  public Window(ViewGroup root, int width, int height, Supplier<Character> picture) {
    this.root = root;
    this.picture = picture;
    root.attach(this);
    root.layout(width, height);
    traverse();
  }

  public void traverse() {
    if (!dirty) return;
    root.layout(root.getWidth(), root.getHeight());
    if (observer.dispatchOnPreDraw()) return;
    dirty = false;
    root.draw();
    shown = picture.get();
  }

  void afterCopy(Runnable answer) { copies.add(new Copy(answer, copyVsyncs)); }

  // the render thread, once the main thread is done with a vsync
  public void render() {
    for (Copy copy : new ArrayList<>(copies)) {
      if (copy.wait-- > 0) continue;
      copies.remove(copy);
      copy.answer.run();
    }
  }
}
