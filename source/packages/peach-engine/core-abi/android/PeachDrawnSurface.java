package dev.peach.core;

import android.graphics.SurfaceTexture;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.TextureView;
import android.view.View;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityNodeProvider;
import java.util.function.LongFunction;

final class PeachDrawnSurface extends TextureView implements TextureView.SurfaceTextureListener {
  private final PeachActivity activity;
  private final View surfaceRoot;
  private final long core;
  private final int surface;
  private final long node;
  private final LongFunction<View> realPeer;
  private PeachDrawnAccessibility accessibility;
  // the GPU takes a new Surface for a new window, and Vulkan refuses the texture a second one
  private SurfaceTexture targetTexture;
  private Surface target;

  PeachDrawnSurface(PeachActivity activity, View surfaceRoot, long core, int surface, long node,
                    LongFunction<View> realPeer) {
    super(activity);
    this.activity = activity;
    this.surfaceRoot = surfaceRoot;
    this.core = core;
    this.surface = surface;
    this.node = node;
    this.realPeer = realPeer;
    setOpaque(false);
    setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
    setSurfaceTextureListener(this);
  }

  @Override protected void onAttachedToWindow() {
    super.onAttachedToWindow();
    prepareSurfaceTexture();
  }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    super.onLayout(changed, left, top, right, bottom);
    prepareSurfaceTexture();
  }

  private void prepareSurfaceTexture() {
    final int width = getWidth(), height = getHeight();
    if (isAvailable() || !isHardwareAccelerated() || width <= 0 || height <= 0) return;
    SurfaceTexture texture = new SurfaceTexture(false);
    texture.setDefaultBufferSize(width, height);
    setSurfaceTexture(texture);
    onSurfaceTextureSizeChanged(texture, width, height);
  }

  void position(int x, int y) {
    setTranslationX(x);
    setTranslationY(y);
  }

  @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() {
    return accessibility();
  }

  @Override public boolean dispatchHoverEvent(MotionEvent event) {
    return accessibility().hover(event) || super.dispatchHoverEvent(event);
  }

  private PeachDrawnAccessibility accessibility() {
    if (accessibility == null)
      accessibility = new PeachDrawnAccessibility(this, surfaceRoot, core, surface, node, realPeer);
    return accessibility;
  }

  @Override public void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height) {
    onSurfaceTextureSizeChanged(texture, width, height);
  }

  @Override public void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height) {
    if (texture != targetTexture) {
      releaseTarget();
      target = new Surface(texture);
      targetTexture = texture;
    }
    activity.updateDrawnSurface(node, target, width, height);
  }

  private void releaseTarget() {
    if (target != null) target.release();
    target = null;
    targetTexture = null;
  }

  @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture texture) {
    activity.updateDrawnSurface(node, null, 0, 0);
    releaseTarget();
    return !activity.retireGPUSurface(0, texture);
  }

  // px of the scroller's content past its top, bottom, left and right edges
  private static native boolean hiddenContent(long core, long node, float density, float[] target);

  boolean hiddenContent(float[] target) {
    return hiddenContent(core, node, getResources().getDisplayMetrics().density, target);
  }

  // the core scrolls this surface by presenting frames, so an EdgeFade over
  // it follows each one
  @Override public void onSurfaceTextureUpdated(SurfaceTexture texture) {
    for (ViewParent parent = getParent(); parent != null; parent = parent.getParent()) {
      if (parent instanceof PeachEdgeFade) {
        ((PeachEdgeFade) parent).scrolled();
        return;
      }
    }
  }
}
