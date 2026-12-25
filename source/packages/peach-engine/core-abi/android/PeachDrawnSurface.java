package dev.peach.core;

import android.graphics.SurfaceTexture;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.TextureView;
import android.view.View;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityNodeProvider;
import java.util.function.LongFunction;

final class PeachDrawnSurface extends PeachTextureView implements TextureView.SurfaceTextureListener {
  private final PeachActivity activity;
  private final long core;
  private final int surface;
  private final long node;
  private final LongFunction<View> realPeer;
  private PeachDrawnAccessibility accessibility;
  // the GPU takes a new Surface for a new window, and Vulkan refuses the texture a second one
  private SurfaceTexture targetTexture;
  private Surface target;

  PeachDrawnSurface(PeachActivity activity, long core, int surface, long node,
                    LongFunction<View> realPeer) {
    super(activity);
    this.activity = activity;
    this.core = core;
    this.surface = surface;
    this.node = node;
    this.realPeer = realPeer;
    setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
    setSurfaceTextureListener(this);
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
      accessibility = new PeachDrawnAccessibility(this, core, surface, node, realPeer);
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

  // returns once the frame handed to the gpu is in this view's texture
  private static native void finishFrame();

  // the window's draw takes the frame right after this. the core scrolls this
  // surface by presenting frames, so an EdgeFade over it follows each one
  @Override public void onSurfaceTextureUpdated(SurfaceTexture texture) {
    finishFrame();
    for (ViewParent parent = getParent(); parent != null; parent = parent.getParent()) {
      if (parent instanceof PeachEdgeFade) {
        ((PeachEdgeFade) parent).scrolled();
        return;
      }
    }
  }
}
