package dev.peach.core;

import android.content.Context;
import android.graphics.SurfaceTexture;
import android.os.Handler;
import android.view.TextureView;

// a TextureView draws a frame once its SurfaceTexture announces it. the announcement is a message,
// so it runs after the traversal of the vsync that queued the frame, and a frame queued over one
// still waiting gets none. frameQueued announces each frame instead, before the traversal that is
// to draw it
class PeachTextureView extends TextureView {
  private SurfaceTexture.OnFrameAvailableListener frameAvailable;

  PeachTextureView(Context context) {
    super(context);
    setOpaque(false);
  }

  @Override protected void onAttachedToWindow() {
    super.onAttachedToWindow();
    prepareSurfaceTexture();
  }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    super.onLayout(changed, left, top, right, bottom);
    prepareSurfaceTexture();
  }

  // Android drops the layers of a window that stops, and a dialog's views hear only that it shows again
  @Override protected void onWindowVisibilityChanged(int visibility) {
    super.onWindowVisibilityChanged(visibility);
    if (visibility == VISIBLE) frameQueued();
  }

  private void prepareSurfaceTexture() {
    final int width = getWidth(), height = getHeight();
    if (isAvailable() || !isHardwareAccelerated() || width <= 0 || height <= 0) return;
    SurfaceTexture texture = new SurfaceTexture(false) {
      @Override public void setOnFrameAvailableListener(OnFrameAvailableListener listener, Handler handler) {
        frameAvailable = listener;
      }
    };
    texture.setDefaultBufferSize(width, height);
    setSurfaceTexture(texture);
    getSurfaceTextureListener().onSurfaceTextureAvailable(texture, width, height);
  }

  final void frameQueued() {
    if (frameAvailable != null) frameAvailable.onFrameAvailable(getSurfaceTexture());
  }
}
