package android.graphics;

import android.os.Handler;

public class SurfaceTexture {
  public interface OnFrameAvailableListener { void onFrameAvailable(SurfaceTexture texture); }

  private OnFrameAvailableListener listener;

  public SurfaceTexture(boolean singleBufferMode) {}
  public void setDefaultBufferSize(int width, int height) {}
  public void setOnFrameAvailableListener(OnFrameAvailableListener listener, Handler handler) { this.listener = listener; }

  public final void queueFrame() {
    if (listener != null) listener.onFrameAvailable(this);
  }
}
