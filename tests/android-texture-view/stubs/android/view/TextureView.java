package android.view;

import android.content.Context;
import android.graphics.SurfaceTexture;

public class TextureView extends View {
  public interface SurfaceTextureListener {
    void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height);
    void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height);
    boolean onSurfaceTextureDestroyed(SurfaceTexture texture);
    void onSurfaceTextureUpdated(SurfaceTexture texture);
  }

  private final SurfaceTexture.OnFrameAvailableListener updateListener = texture -> {
    updateLayer = true;
    invalidate();
  };
  private SurfaceTexture surface;
  private SurfaceTextureListener listener;
  private boolean layer, updateLayer, picture;

  public TextureView(Context context) { super(context); }
  public void setOpaque(boolean opaque) {}
  public boolean isAvailable() { return surface != null; }
  public SurfaceTexture getSurfaceTexture() { return surface; }
  public SurfaceTextureListener getSurfaceTextureListener() { return listener; }
  public void setSurfaceTextureListener(SurfaceTextureListener listener) { this.listener = listener; }
  public void setSurfaceTexture(SurfaceTexture texture) { surface = texture; }

  // whether the window's last draw had a frame of this view's to show
  public final boolean hasPicture() { return picture; }

  @Override protected void destroyHardwareResources() { layer = false; }

  @Override protected void draw() {
    if (!layer) {
      layer = true;
      picture = false;
      if (surface == null) surface = new SurfaceTexture(false);
      surface.setOnFrameAvailableListener(updateListener, null);
    }
    if (!updateLayer) return;
    updateLayer = false;
    picture = true;
    listener.onSurfaceTextureUpdated(surface);
  }
}
