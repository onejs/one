package android.view;

import java.util.ArrayList;
import java.util.List;

// answers a frame callback at the first vsync it is due by, whatever the activity's state
public class Choreographer {
  public interface FrameCallback { void doFrame(long time); }

  private static final class Post {
    final FrameCallback callback;
    final long due;

    Post(FrameCallback callback, long due) {
      this.callback = callback;
      this.due = due;
    }
  }

  private static Choreographer instance = new Choreographer();
  private final List<Post> posts = new ArrayList<>();
  private long now;

  public static Choreographer getInstance() { return instance; }
  public static void reset() { instance = new Choreographer(); }

  public void postFrameCallbackDelayed(FrameCallback callback, long delay) {
    posts.add(new Post(callback, now + delay));
  }

  public void removeFrameCallback(FrameCallback callback) {
    posts.removeIf(post -> post.callback == callback);
  }

  // ms
  public void vsync(long time) {
    now = time;
    List<Post> due = new ArrayList<>(posts);
    due.removeIf(post -> post.due > now);
    posts.removeAll(due);
    for (Post post : due) post.callback.doFrame(time * 1_000_000);
  }
}
