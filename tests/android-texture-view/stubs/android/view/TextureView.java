package android.view;

import android.content.Context;
import android.graphics.SurfaceTexture;

// a draw takes a frame only after the update listener heard of one, as in Android's TextureView
public class TextureView extends View {
  public interface SurfaceTextureListener {
    void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height);
    void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height);
    boolean onSurfaceTextureDestroyed(SurfaceTexture texture);
    void onSurfaceTextureUpdated(SurfaceTexture texture);
  }

  private final SurfaceTexture.OnFrameAvailableListener updateListener = texture -> update();
  private SurfaceTexture surface;
  private SurfaceTextureListener listener;
  private boolean layer, updateLayer;

  public TextureView(Context context) { super(context); }
  public void setOpaque(boolean opaque) {}
  public boolean isAvailable() { return surface != null; }
  public SurfaceTexture getSurfaceTexture() { return surface; }
  public SurfaceTextureListener getSurfaceTextureListener() { return listener; }
  public void setSurfaceTextureListener(SurfaceTextureListener next) { listener = next; }

  public void setSurfaceTexture(SurfaceTexture next) {
    surface = next;
    update();
  }

  public void setVisibility(int visibility) {
    if (visibility == VISIBLE) {
      surface.setOnFrameAvailableListener(updateListener, null);
      update();
    } else surface.setOnFrameAvailableListener(null);
  }

  // whether this vsync's traversal drew a new frame
  public boolean traverse() {
    if (!dirty) return false;
    dirty = false;
    if (!layer) {
      layer = true;
      surface.setOnFrameAvailableListener(updateListener, null);
    }
    if (!updateLayer) return false;
    updateLayer = false;
    return surface.takeFrame();
  }

  private void update() {
    updateLayer = true;
    invalidate();
  }
}
