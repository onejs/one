package android.graphics;

import android.os.Handler;

// holds one waiting frame, as Android's queue does here: a frame queued over it replaces it unannounced
public class SurfaceTexture {
  public interface OnFrameAvailableListener { void onFrameAvailable(SurfaceTexture texture); }

  private OnFrameAvailableListener listener;
  private boolean waiting;

  public SurfaceTexture(boolean singleBufferMode) {}
  public void setDefaultBufferSize(int width, int height) {}
  public void setOnFrameAvailableListener(OnFrameAvailableListener next) {
    setOnFrameAvailableListener(next, null);
  }
  public void setOnFrameAvailableListener(OnFrameAvailableListener next, Handler handler) {
    listener = next;
  }

  public void queueFrame() {
    if (waiting) return;
    waiting = true;
    OnFrameAvailableListener announced = listener;
    if (announced != null) Handler.messages.add(() -> announced.onFrameAvailable(this));
  }

  public boolean takeFrame() {
    boolean taken = waiting;
    waiting = false;
    return taken;
  }
}
