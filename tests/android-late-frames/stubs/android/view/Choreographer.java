package android.view;

import android.os.Handler;
import android.os.Looper;
import android.os.Phone;

/** Calls back at the next vsync, or once the main thread is free, with the time of the last vsync by then. */
public final class Choreographer {
  public interface FrameCallback { void doFrame(long time); }
  public interface VsyncCallback { void onVsync(FrameData data); }
  public record FrameTimeline(long getDeadlineNanos, long getExpectedPresentationTimeNanos) {}
  public record FrameData(long getFrameTimeNanos, FrameTimeline getPreferredFrameTimeline) {}

  private static final long MS = 1_000_000;
  private static final Choreographer MAIN = new Choreographer();
  /** The window's own turn, at the end of each frame. */
  public static Runnable traversal = () -> {};

  private final Handler handler = new Handler(Looper.getMainLooper());
  private VsyncCallback asked;
  private final Runnable frame = this::frame;

  private Choreographer() {}

  public static Choreographer getInstance() { return MAIN; }

  public void postVsyncCallback(VsyncCallback callback) {
    asked = callback;
    handler.postDelayed(frame, Phone.REFRESH - Phone.now % Phone.REFRESH);
  }

  public void removeVsyncCallback(VsyncCallback callback) {
    asked = null;
    handler.removeCallbacks(frame);
  }

  public void postFrameCallbackDelayed(FrameCallback callback, long delay) { throw new UnsupportedOperationException(); }
  public void removeFrameCallback(FrameCallback callback) { throw new UnsupportedOperationException(); }

  private void frame() {
    VsyncCallback callback = asked;
    asked = null;
    long vsync = Phone.now - Phone.now % Phone.REFRESH;
    callback.onVsync(new FrameData(vsync * MS, new FrameTimeline((vsync + Phone.REFRESH) * MS, (vsync + 2 * Phone.REFRESH) * MS)));
    traversal.run();
  }
}
