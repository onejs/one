package dev.peach.core;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.view.View;

final class PeachVector extends View {
  private Bitmap bitmap;
  private long revision = -1;
  private float density;

  PeachVector(Context context) {
    super(context);
  }

  private static native long raster(long core, long node, long previous, Bitmap bitmap, float density);
  static native long decodeSvg(byte[] encoded, String url);
  static native void releaseSvg(long svg);
  static native int[] svgSize(long svg);
  static native boolean rasterSvg(long svg, Bitmap bitmap);

  void update(long core, long node, int width, int height, float scale) {
    if (width <= 0 || height <= 0 || (long) width * height > 16 * 1024 * 1024) {
      if (bitmap != null) {
        bitmap = null;
        invalidate();
      }
      return;
    }

    if (bitmap == null || bitmap.getWidth() != width || bitmap.getHeight() != height) {
      bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
      bitmap.setDensity(Bitmap.DENSITY_NONE);
      revision = -1;
    }
    if (density != scale) {
      density = scale;
      revision = -1;
    }
    long next = raster(core, node, revision, bitmap, density);
    if (next != revision) {
      revision = next;
      invalidate();
    }
  }

  @Override protected void onDraw(Canvas canvas) {
    if (bitmap != null && revision != -1) canvas.drawBitmap(bitmap, 0, 0, null);
  }
}
