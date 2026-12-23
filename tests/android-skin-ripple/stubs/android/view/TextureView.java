package android.view;

import android.content.Context;
import android.graphics.SurfaceTexture;

// a draw takes the frame that waits only once the update listener heard of it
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
  public void setSurfaceTextureListener(SurfaceTextureListener next) { listener = next; }

  public void setSurfaceTexture(SurfaceTexture next) {
    surface = next;
    updateLayer = true;
  }

  // whether the window's last draw had a frame of this view's to show
  public boolean hasPicture() { return picture; }

  @Override protected void draw() {
    if (!layer) {
      layer = true;
      surface.setOnFrameAvailableListener(updateListener, null);
    }
    if (!updateLayer) return;
    updateLayer = false;
    picture |= surface.takeFrame();
    listener.onSurfaceTextureUpdated(surface);
  }

  @Override protected void onDetachedFromWindow() {
    if (surface == null) return;
    listener.onSurfaceTextureDestroyed(surface);
    surface = null;
  }
}
