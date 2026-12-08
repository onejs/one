package dev.peach.core;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.view.View;

final class PeachDrawing extends View {
  private final long node;
  private Bitmap bitmap;
  private boolean dirty = true;
  private boolean rendered;
  private float density;

  PeachDrawing(Context context, long node) {
    super(context);
    this.node = node;
  }

  void pictureChanged() {
    dirty = true;
    invalidate();
  }

  @Override protected void onDraw(Canvas canvas) {
    int width = getWidth();
    int height = getHeight();
    if (width <= 0 || height <= 0 || (long) width * height > 16 * 1024 * 1024) return;
    if (bitmap == null || bitmap.getWidth() != width || bitmap.getHeight() != height) {
      bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
      bitmap.setDensity(Bitmap.DENSITY_NONE);
      dirty = true;
    }
    float scale = getResources().getDisplayMetrics().density;
    if (dirty || density != scale) {
      density = scale;
      dirty = false;
      rendered = raster(node, bitmap, density);
    }
    if (rendered) canvas.drawBitmap(bitmap, 0, 0, null);
  }

  private static native boolean raster(long node, Bitmap bitmap, float density);
}
