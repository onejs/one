package android.view;

import android.os.Build;
import android.os.Handler;
import java.util.ArrayList;
import java.util.List;

public class Choreographer {
  public interface FrameCallback { void doFrame(long frameTimeNanos); }
  public interface VsyncCallback { void onVsync(FrameData data); }
  public record FrameTimeline(long shown) {
    public long getExpectedPresentationTimeNanos() { return shown; }
  }
  public record FrameData(long vsync, long shown) {
    public long getFrameTimeNanos() { return vsync; }
    public FrameTimeline getPreferredFrameTimeline() { return new FrameTimeline(shown); }
  }
  private record Pending(Object callback, long due) {}

  private static Choreographer instance = new Choreographer();
  private final List<Pending> pending = new ArrayList<>();

  public static Choreographer getInstance() { return instance; }
  public static void reset() { instance = new Choreographer(); }
  public void postFrameCallbackDelayed(FrameCallback callback, long delayMillis) {
    pending.add(new Pending(callback, Handler.now + delayMillis));
  }
  public void removeFrameCallback(FrameCallback callback) { remove(callback); }
  public void postVsyncCallback(VsyncCallback callback) {
    since33();
    pending.add(new Pending(callback, Handler.now));
  }
  public void removeVsyncCallback(VsyncCallback callback) {
    since33();
    remove(callback);
  }

  // the display's vsync, whose picture it is to show at `shown`
  public void vsync(long vsync, long shown) {
    List<Pending> due = pending.stream().filter(callback -> callback.due <= Handler.now).toList();
    pending.removeAll(due);
    for (Pending callback : due) {
      if (callback.callback instanceof FrameCallback frame) frame.doFrame(vsync);
      else ((VsyncCallback) callback.callback).onVsync(new FrameData(vsync, shown));
    }
  }

  private void remove(Object callback) { pending.removeIf(each -> each.callback == callback); }
  private static void since33() {
    if (Build.VERSION.SDK_INT < 33) throw new NoSuchMethodError("Choreographer's vsync callbacks");
  }
}
