package dev.peach.core;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.util.LruCache;
import android.view.View;
import java.util.Arrays;

final class PeachVector extends View implements PeachBackground.Content {
  // a list repeats its icons, so every view that shows the same small picture shares it, as PeachVector.mm's do
  private static final int SHARED_EDGE = 128;
  private static final LruCache<Drawing, Bitmap> pictures = new LruCache<Drawing, Bitmap>(8 * 1024 * 1024) {
    @Override protected int sizeOf(Drawing drawing, Bitmap picture) {
      return drawing.record.length + picture.getByteCount();
    }
  };

  // all a picture is drawn from
  private static final class Drawing {
    private final byte[] record;
    private final int width, height;
    private final float density;

    Drawing(byte[] record, int width, int height, float density) {
      this.record = record;
      this.width = width;
      this.height = height;
      this.density = density;
    }

    @Override public boolean equals(Object other) {
      if (!(other instanceof Drawing)) return false;
      Drawing drawing = (Drawing) other;
      return width == drawing.width && height == drawing.height && density == drawing.density
          && Arrays.equals(record, drawing.record);
    }

    @Override public int hashCode() {
      return 31 * (31 * (31 * Arrays.hashCode(record) + width) + height) + Float.floatToIntBits(density);
    }
  }

  private Bitmap bitmap;
  private long revision = -1;
  private float density;

  PeachVector(Context context) {
    super(context);
  }

  static void trim() { pictures.evictAll(); }

  private static native long revision(long core, long node);
  private static native byte[] record(long core, long node);
  private static native long raster(long core, long node, long previous, Bitmap bitmap, float density);
  static native long decodeSvg(byte[] encoded, String url);
  static native long retainSvg(long svg);
  static native void releaseSvg(long svg);
  static native int[] svgSize(long svg);
  static native long resourceSvg(long core, int image);
  // an empty size draws the svg at its own
  static native long rasterSvg(long svg, Bitmap bitmap, float width, float height);

  void update(long core, long node, int width, int height, float scale) {
    if (width <= 0 || height <= 0 || (long) width * height > 16 * 1024 * 1024) {
      if (bitmap != null) {
        bitmap = null;
        invalidate();
      }
      return;
    }

    boolean resized = bitmap == null || bitmap.getWidth() != width || bitmap.getHeight() != height;
    if (resized || density != scale) {
      density = scale;
      revision = -1;
    }
    long next;
    if (width <= SHARED_EDGE && height <= SHARED_EDGE) {
      next = revision(core, node);
      if (next < 0) {
        if (bitmap != null) {
          bitmap = null;
          revision = -1;
          invalidate();
        }
        return;
      }
      if (next != revision) bitmap = shared(core, node, width, height, density);
    } else {
      if (resized) bitmap = blank(width, height);
      next = raster(core, node, revision, bitmap, density);
    }
    if (next != revision) {
      revision = next;
      invalidate();
    }
  }

  private static Bitmap shared(long core, long node, int width, int height, float density) {
    Drawing drawing = new Drawing(record(core, node), width, height, density);
    Bitmap picture = pictures.get(drawing);
    if (picture == null) {
      picture = blank(width, height);
      raster(core, node, -1, picture, density);
      pictures.put(drawing, picture);
    }
    return picture;
  }

  private static Bitmap blank(int width, int height) {
    Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
    bitmap.setDensity(Bitmap.DENSITY_NONE);
    return bitmap;
  }

  @Override public void draw(Canvas canvas) {
    PeachBackground.drawView(this, canvas);
  }
  @Override public void drawContent(Canvas canvas) { super.draw(canvas); }

  @Override protected void onDraw(Canvas canvas) {
    if (bitmap != null && revision != -1) canvas.drawBitmap(bitmap, 0, 0, null);
  }
}
