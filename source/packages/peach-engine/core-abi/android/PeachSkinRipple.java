package dev.peach.core;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.os.Build;
import android.view.PixelCopy;
import android.view.Surface;
import android.view.TextureView;
import android.view.ViewTreeObserver;
import android.view.Window;
import android.widget.FrameLayout;
import android.widget.ImageView;

// ripples the old skin away over the new one. Android copies the window's last frame a frame or two
// after it is asked, so the window keeps that frame, and the app's frames wait, until the copy is
// there to cover the new skin
final class PeachSkinRipple {
  // draws the copy into the surface, seconds into the ripple
  interface Shader {
    boolean prepare(Bitmap image, String source);
    void setSurface(Surface surface);
    boolean draw(float seconds);
    void release();
  }

  // the held image of the old skin covers the surface until the ripple's first frame
  private static final class Cover extends FrameLayout implements TextureView.SurfaceTextureListener {
    final PeachTextureView surface;
    final ImageView held;
    final double duration;
    private final Shader shader;
    long start;

    Cover(Context context, Bitmap image, double duration, Shader shader) {
      super(context);
      this.duration = duration;
      this.shader = shader;
      surface = new PeachTextureView(context);
      surface.setSurfaceTextureListener(this);
      held = new ImageView(context);
      held.setImageBitmap(image);
      held.setScaleType(ImageView.ScaleType.FIT_XY);
      addView(surface, new LayoutParams(image.getWidth(), image.getHeight()));
      addView(held, new LayoutParams(image.getWidth(), image.getHeight()));
      setTranslationZ(Float.MAX_VALUE);
      setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
    }

    @Override public void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height) {
      Surface target = new Surface(texture);
      shader.setSurface(target);
      target.release();
    }
    @Override public void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height) {}
    @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture texture) { return true; }
    @Override public void onSurfaceTextureUpdated(SurfaceTexture texture) {}
  }

  private final FrameLayout root;
  private final PeachFrameLoop frames;
  private final Shader shader;
  private final ViewTreeObserver.OnPreDrawListener keepLastFrame = () -> false;
  private int changes, copies;
  private Cover cover;

  PeachSkinRipple(FrameLayout root, PeachFrameLoop frames, Shader shader) {
    this.root = root;
    this.frames = frames;
    this.shader = shader;
  }

  // before the new skin is drawn. duration is in ms
  void start(Window window, String source, double duration) {
    if (Build.VERSION.SDK_INT < 26) return;
    int change = ++changes;
    if (!ValueAnimator.areAnimatorsEnabled()) {
      clear();
      return;
    }
    int width = root.getWidth(), height = root.getHeight();
    if (!root.isShown() || !root.hasWindowFocus() || width == 0 || height == 0) return;
    int[] location = new int[2];
    root.getLocationInWindow(location);
    Rect rect = new Rect(location[0], location[1], location[0] + width, location[1] + height);
    Bitmap image = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
    hold();
    try {
      PixelCopy.request(window, rect, image, result -> {
        release();
        if (result != PixelCopy.SUCCESS || change != changes ||
            width != root.getWidth() || height != root.getHeight() || !ValueAnimator.areAnimatorsEnabled()) {
          image.recycle();
          return;
        }
        clear();
        if (!shader.prepare(image, source)) {
          image.recycle();
          return;
        }
        cover = new Cover(root.getContext(), image, duration, shader);
        root.addView(cover, new FrameLayout.LayoutParams(width, height));
      }, root.getHandler());
    } catch (IllegalArgumentException unavailable) {
      release();
      image.recycle();
    }
  }

  // in the app's frame, at its display time in ns. true while the ripple needs the next one
  boolean step(long time) {
    if (cover == null || !cover.surface.isAvailable()) return false;
    if (cover.start == 0) cover.start = time;
    double elapsed = (time - cover.start) / 1_000_000.0;
    if (!ValueAnimator.areAnimatorsEnabled() || elapsed >= cover.duration ||
        cover.getWidth() != root.getWidth() || cover.getHeight() != root.getHeight() ||
        !shader.draw((float) (elapsed / 1000))) {
      clear();
      return false;
    }
    cover.surface.frameQueued();
    // not once the surface drew: a view removed while its parent draws ends the app on Android 16
    cover.removeView(cover.held);
    return true;
  }

  void close() {
    ++changes;
    clear();
  }

  private void clear() {
    if (cover == null) return;
    root.removeView(cover);
    cover = null;
    shader.release();
  }

  private void hold() {
    if (copies++ > 0) return;
    frames.hold();
    root.getViewTreeObserver().addOnPreDrawListener(keepLastFrame);
  }

  private void release() {
    if (--copies > 0) return;
    root.getViewTreeObserver().removeOnPreDrawListener(keepLastFrame);
    frames.release();
  }
}
