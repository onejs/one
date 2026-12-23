package android.graphics;

import android.os.Handler;

public class SurfaceTexture {
  public interface OnFrameAvailableListener { void onFrameAvailable(SurfaceTexture texture); }

  private boolean waiting;

  public SurfaceTexture(boolean singleBufferMode) {}
  public void setDefaultBufferSize(int width, int height) {}
  public void setOnFrameAvailableListener(OnFrameAvailableListener listener, Handler handler) {}

  public void queueFrame() { waiting = true; }

  // false where no frame was queued since the last one taken
  public boolean takeFrame() {
    boolean taken = waiting;
    waiting = false;
    return taken;
  }
}
