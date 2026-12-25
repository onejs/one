package dev.peach.core;

import android.graphics.Bitmap;
import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.function.IntFunction;

final class PeachBackground extends LayerDrawable {
  private static final int DASHED = 1;
  private static final int DOTTED = 2;
  private static final int BORDER = 2;
  private static final int DOUBLE = 3;
  private static final int BOX_SHADOW = 7;
  private static final int GRADIENT = 8;
  private static final int IMAGE = 15;
  private static final int TEXT_CLIP = 1 << 8;
  private static final int BORDER_AREA_CLIP = 1 << 9;
  private static final int NEAREST = 1 << 10;
  private static final int RADIAL = 1;
  private static final int CONIC = 2;
  private static native double[] read(long core, long node);
  static native double blur(long core, long node);
  private final Path shape = new Path();
  private float[] radii;
  private Paint outlinePaint;
  private float outlineWidth, outlineOffset;
  private int outlineStyle;
  private final double[] border;
  // box shadows: x, y, blur sigma, spread, rgba, inset
  private final ArrayList<double[]> shadows;
  // the padding box inside the border, where inset shadows draw
  private final RectF paddingBox = new RectF();
  private final float[] paddingCorners = new float[8];
  private final float density;
  private Path[] borderPaths;
  // a border of one color whose sides differ in width fills between the border box and the padding box.
  // as a path, android would draw it on the cpu into a texture the size of the box
  private Paint ringPaint;
  private final RectF borderBox = new RectF();
  private final float[] borderCorners = new float[8];
  // the padding box a border leaves, which clipped content stays inside
  Path contentClip;
  private Paint[] borderPaints;

  static PeachBackground create(long core, long node, boolean painted, float density,
                                IntFunction<PeachImageLoader.Picture> images) {
    double[] layers = painted ? read(core, node) : null;
    double[] border = null;
    ArrayList<double[]> shadows = new ArrayList<>();
    ArrayList<Drawable> children = new ArrayList<>();
    children.add(new ColorDrawable());
    for (int index = 0; layers != null && index < layers.length;) {
      int flags = (int) layers[index++];
      int length = (int) layers[index++];
      int offset = index;
      index += length;
      if ((flags & (TEXT_CLIP | BORDER_AREA_CLIP)) != 0) continue;
      if (flags == BORDER && length == 21) {
        border = Arrays.copyOfRange(layers, offset, index);
        continue;
      }
      if (flags == BOX_SHADOW && length == 9) {
        shadows.add(Arrays.copyOfRange(layers, offset, index));
        continue;
      }
      if ((flags & ~NEAREST) == IMAGE) {
        PeachImageLoader.Picture picture = images.apply((int) layers[offset]);
        if (picture != null && picture.bitmap != null)
          children.add(new TileLayer(layers, offset + 1, length == 13 ? offset + 9 : -1,
              picture.bitmap, (flags & NEAREST) == 0, null, null, -1, 0));
      } else if (flags == GRADIENT) {
        int count = (int) layers[offset + 4];
        int extra = length - 5 - count * 5;
        int shape = (extra & 1) != 0 ? (int) layers[offset + 5 + count * 5] : 0;
        int[] colors = new int[count];
        float[] positions = new float[count];
        int stopOffset = offset + 5;
        for (int stop = 0; stop < count; stop++, stopOffset += 5) {
          positions[stop] = (float) layers[stopOffset];
          colors[stop] = Color.argb((float) layers[stopOffset + 4], (float) layers[stopOffset + 1],
              (float) layers[stopOffset + 2], (float) layers[stopOffset + 3]);
        }
        children.add(new TileLayer(layers, (extra & 8) != 0 ? stopOffset + (extra & 1) : -1,
            (extra & 4) != 0 ? index - 4 : -1, null, false, colors, positions, offset, shape));
      }
    }
    return new PeachBackground(children.toArray(new Drawable[0]), border, shadows, density);
  }

  private static final class TileLayer extends Drawable {
    private final double[] values;
    private final int tile, clip, gradient, shape;
    private final Bitmap bitmap;
    private final int[] colors;
    private final float[] positions;
    private final Paint paint = new Paint();
    private final RectF clipped = new RectF();
    private final RectF destination = new RectF();
    private float firstX, firstY, tileWidth, tileHeight, stepX, stepY;
    private int columns, rows;

    TileLayer(double[] values, int tile, int clip, Bitmap bitmap, boolean filter,
              int[] colors, float[] positions, int gradient, int shape) {
      this.values = values;
      this.tile = tile;
      this.clip = clip;
      this.bitmap = bitmap;
      this.colors = colors;
      this.positions = positions;
      this.gradient = gradient;
      this.shape = shape;
      paint.setFilterBitmap(filter);
    }

    @Override protected void onBoundsChange(Rect bounds) {
      float width = bounds.width();
      float height = bounds.height();
      clipped.set(bounds);
      if (clip >= 0) {
        clipped.top += height * values[clip];
        clipped.right -= width * values[clip + 1];
        clipped.bottom -= height * values[clip + 2];
        clipped.left += width * values[clip + 3];
      }
      if (tile < 0) {
        firstX = bounds.left;
        firstY = bounds.top;
        tileWidth = width;
        tileHeight = height;
        columns = rows = 1;
      } else {
        firstX = bounds.left + width * (float) values[tile];
        firstY = bounds.top + height * (float) values[tile + 1];
        tileWidth = width * (float) values[tile + 2];
        tileHeight = height * (float) values[tile + 3];
        columns = (int) values[tile + 4];
        rows = (int) values[tile + 5];
        stepX = width * (float) values[tile + 6];
        stepY = height * (float) values[tile + 7];
      }
      if (gradient < 0) return;
      float x0 = tileWidth * (float) values[gradient];
      float y0 = tileHeight * (float) values[gradient + 1];
      float x1 = tileWidth * (float) values[gradient + 2];
      float y1 = tileHeight * (float) values[gradient + 3];
      if (colors.length == 1 || (x0 == x1 && y0 == y1)) {
        paint.setShader(null);
        paint.setColor(colors[colors.length - 1]);
      } else {
        paint.setColor(Color.BLACK);
        paint.setShader(gradientShader(x0, y0, x1, y1));
      }
    }

    // a radial record's second point is the center plus both radii; a conic one's points
    // along the angle where the sweep starts
    private Shader gradientShader(float x0, float y0, float x1, float y1) {
      if (shape == 0) return new LinearGradient(x0, y0, x1, y1, colors, positions, Shader.TileMode.CLAMP);
      Matrix matrix = new Matrix();
      Shader shader;
      if (shape == RADIAL) {
        shader = new RadialGradient(x0, y0, x1 - x0, colors, positions, Shader.TileMode.CLAMP);
        matrix.setScale(1, (y1 - y0) / (x1 - x0), x0, y0);
      } else {
        shader = new SweepGradient(x0, y0, colors, positions);
        matrix.setRotate((float) Math.toDegrees(Math.atan2(y1 - y0, x1 - x0)), x0, y0);
      }
      shader.setLocalMatrix(matrix);
      return shader;
    }

    @Override public void draw(Canvas canvas) {
      int restore = canvas.save();
      canvas.clipRect(clipped);
      for (int row = 0; row < rows; row++) {
        float y = firstY + row * stepY;
        for (int column = 0; column < columns; column++) {
          float x = firstX + column * stepX;
          if (bitmap != null) {
            destination.set(x, y, x + tileWidth, y + tileHeight);
            canvas.drawBitmap(bitmap, null, destination, paint);
          } else {
            int saved = canvas.save();
            canvas.translate(x, y);
            canvas.drawRect(0, 0, tileWidth, tileHeight, paint);
            canvas.restoreToCount(saved);
          }
        }
      }
      canvas.restoreToCount(restore);
    }

    @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
    @Override public void setColorFilter(ColorFilter filter) { paint.setColorFilter(filter); }
    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
  }

  private PeachBackground(Drawable[] layers, double[] border, ArrayList<double[]> shadows, float density) {
    super(layers);
    this.border = border;
    this.shadows = shadows;
    this.density = density;
  }

  void setColor(int color) { ((ColorDrawable) getDrawable(0)).setColor(color); }

  void setRadii(float[] next, float density) {
    if (next != null) for (int i = 0; i < 4; i++) next[i] *= density;
    if (Arrays.equals(radii, next)) return;
    radii = next;
    updateShape(getBounds());
    invalidateSelf();
  }

  void setOutline(float width, float offset, int color, int style) {
    if (width <= 0 || Color.alpha(color) == 0) {
      if (outlinePaint != null) {
        outlinePaint = null;
        invalidateSelf();
      }
      return;
    }
    if (outlinePaint != null && outlineWidth == width && outlineOffset == offset
        && outlinePaint.getColor() == color && outlineStyle == style) return;
    if (outlinePaint == null) outlinePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    outlineWidth = width;
    outlineOffset = offset;
    outlineStyle = style;
    outlinePaint.setStyle(Paint.Style.STROKE);
    outlinePaint.setColor(color);
    strokeStyle(outlinePaint, style, style == DOUBLE && width >= 3 ? Math.round(width / 3) : width);
    invalidateSelf();
  }

  @Override protected void onBoundsChange(Rect bounds) {
    super.onBoundsChange(bounds);
    updateShape(bounds);
  }

  private void updateShape(Rect bounds) {
    shape.rewind();
    if (radii != null) shape.addRoundRect(new RectF(bounds), new float[] {
        radii[0], radii[0], radii[1], radii[1], radii[2], radii[2], radii[3], radii[3]
    }, Path.Direction.CW);
    updateBorder(bounds);
  }

  private void updateBorder(Rect bounds) {
    borderPaths = null;
    borderPaints = null;
    ringPaint = null;
    contentClip = null;
    paddingBox.setEmpty();
    if (bounds.isEmpty()) return;
    float[] widths = new float[4];
    if (border != null) for (int side = 0; side < 4; side++) widths[side] = (float) border[side] * density;
    RectF outer = borderBox;
    outer.set(bounds);
    float[] corners = borderCorners;
    Arrays.fill(corners, 0);
    if (radii != null) {
      // overlapping radii shrink by one factor, as css and Skia round rects do
      float scale = Math.min(1, Math.min(
          Math.min(outer.width() / (radii[0] + radii[1]), outer.width() / (radii[3] + radii[2])),
          Math.min(outer.height() / (radii[0] + radii[3]), outer.height() / (radii[1] + radii[2]))));
      for (int corner = 0; corner < 4; corner++) corners[corner * 2] = corners[corner * 2 + 1] = radii[corner] * scale;
    }
    RectF inner = paddingBox;
    inner.set(outer.left + widths[3], outer.top + widths[0], outer.right - widths[1], outer.bottom - widths[2]);
    float[] innerCorners = paddingCorners;
    for (int corner = 0; corner < 4; corner++) {
      innerCorners[corner * 2] = Math.max(0, corners[corner * 2] - widths[corner == 0 || corner == 3 ? 3 : 1]);
      innerCorners[corner * 2 + 1] = Math.max(0, corners[corner * 2 + 1] - widths[corner < 2 ? 0 : 2]);
    }
    if (border == null) return;
    contentClip = new Path();
    if (inner.width() > 0 && inner.height() > 0)
      contentClip.addRoundRect(inner, innerCorners, Path.Direction.CW);
    boolean sameWidths = widths[0] == widths[1] && widths[0] == widths[2] && widths[0] == widths[3];
    // a side without width shows no color
    int shown = 0;
    while (shown < 3 && widths[shown] <= 0) shown++;
    boolean sameColors = true;
    for (int side = shown + 1; side < 4; side++)
      sameColors &= widths[side] <= 0 || sideColor(side) == sideColor(shown);
    int style = (int) border[20];
    if (style != 0 && sameWidths && sameColors) {
      float width = widths[0];
      int lines = style == DOUBLE && width >= 3 ? 2 : 1;
      float stroke = lines == 2 ? Math.round(width / 3) : width;
      borderPaths = new Path[lines];
      borderPaints = new Paint[lines];
      for (int line = 0; line < lines; line++) {
        float inset = line == 0 ? stroke / 2 : width - stroke / 2;
        RectF centerline = new RectF(outer);
        centerline.inset(inset, inset);
        float[] curve = new float[8];
        for (int index = 0; index < 8; index++) curve[index] = Math.max(0, corners[index] - inset);
        borderPaths[line] = new Path();
        borderPaths[line].addRoundRect(centerline, curve, Path.Direction.CW);
        borderPaints[line] = new Paint(Paint.ANTI_ALIAS_FLAG);
        borderPaints[line].setStyle(Paint.Style.STROKE);
        borderPaints[line].setColor(sideColor(shown));
        strokeStyle(borderPaints[line], style, stroke);
      }
      return;
    }
    if (sameColors) {
      ringPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
      ringPaint.setColor(sideColor(shown));
      return;
    }
    Path ring = new Path();
    ring.addRoundRect(outer, corners, Path.Direction.CW);
    ring.op(contentClip, Path.Op.DIFFERENCE);
    float[] outside = {outer.left, outer.top, outer.right, outer.top, outer.right, outer.bottom, outer.left, outer.bottom};
    // two sides meet on the line through the corners of the border and padding boxes, which a
    // rounded corner follows past the padding box
    float reach = Math.min(outer.width() / 2 / Math.max(widths[1], widths[3]),
        outer.height() / 2 / Math.max(widths[0], widths[2]));
    float left = outer.left + widths[3] * reach, top = outer.top + widths[0] * reach;
    float right = outer.right - widths[1] * reach, bottom = outer.bottom - widths[2] * reach;
    float[] inside = {left, top, right, top, right, bottom, left, bottom};
    ArrayList<Path> paths = new ArrayList<>();
    ArrayList<Paint> paints = new ArrayList<>();
    for (int side = 0; side < 4; side++) {
      if (widths[side] <= 0) continue;
      int next = (side + 1) % 4;
      Path face = new Path();
      face.moveTo(outside[side * 2], outside[side * 2 + 1]);
      face.lineTo(outside[next * 2], outside[next * 2 + 1]);
      face.lineTo(inside[next * 2], inside[next * 2 + 1]);
      face.lineTo(inside[side * 2], inside[side * 2 + 1]);
      face.close();
      face.op(ring, Path.Op.INTERSECT);
      Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
      paint.setColor(sideColor(side));
      paths.add(face);
      paints.add(paint);
    }
    borderPaths = paths.toArray(new Path[0]);
    borderPaints = paints.toArray(new Paint[0]);
  }

  private int sideColor(int side) {
    int at = 4 + side * 4;
    return Color.argb((float) border[at + 3], (float) border[at], (float) border[at + 1], (float) border[at + 2]);
  }

  private static void strokeStyle(Paint paint, int style, float width) {
    paint.setStrokeWidth(width);
    paint.setStrokeCap(style == DOTTED ? Paint.Cap.ROUND : Paint.Cap.BUTT);
    paint.setPathEffect(style == DASHED ? new DashPathEffect(new float[] {3 * width, 3 * width}, 0)
        : style == DOTTED ? new DashPathEffect(new float[] {0, 2 * width}, 0) : null);
  }

  // a box shadow draws outside its box only, as css clips it there
  private void drawShadows(Canvas canvas) {
    Rect bounds = getBounds();
    int restore = canvas.save();
    if (radii == null) canvas.clipOutRect(bounds);
    else canvas.clipOutPath(shape);
    Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    for (double[] shadow : shadows) {
      if (shadow[8] != 0) continue;
      float spread = (float) shadow[3] * density;
      float sigma = (float) shadow[2] * density;
      RectF box = new RectF(bounds);
      box.offset((float) shadow[0] * density, (float) shadow[1] * density);
      box.inset(-spread, -spread);
      paint.setColor(Color.argb((float) shadow[7], (float) shadow[4], (float) shadow[5], (float) shadow[6]));
      // skia turns a mask filter's radius into the sigma 0.57735 * radius + 0.5
      paint.setMaskFilter(sigma > 0.5f ? new BlurMaskFilter((sigma - 0.5f) / 0.57735f, BlurMaskFilter.Blur.NORMAL) : null);
      float[] corners = new float[8];
      if (radii != null) for (int corner = 0; corner < 4; corner++)
        corners[corner * 2] = corners[corner * 2 + 1] = radii[corner] == 0 ? 0 : Math.max(0, radii[corner] + spread);
      Path path = new Path();
      path.addRoundRect(box, corners, Path.Direction.CW);
      canvas.drawPath(path, paint);
    }
    canvas.restoreToCount(restore);
  }

  // an inset shadow draws inside the padding box, around its box moved by the offset and
  // shrunk by the spread, over the background and under the border
  private void drawInsetShadows(Canvas canvas) {
    if (paddingBox.isEmpty()) return;
    Path padding = new Path();
    padding.addRoundRect(paddingBox, paddingCorners, Path.Direction.CW);
    int restore = canvas.save();
    canvas.clipPath(padding);
    Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    for (double[] shadow : shadows) {
      if (shadow[8] == 0) continue;
      float x = (float) shadow[0] * density, y = (float) shadow[1] * density;
      float spread = (float) shadow[3] * density;
      float sigma = (float) shadow[2] * density;
      RectF hole = new RectF(paddingBox);
      hole.offset(x, y);
      hole.inset(spread, spread);
      float[] corners = new float[8];
      for (int index = 0; index < 8; index++)
        corners[index] = paddingCorners[index] == 0 ? 0 : Math.max(0, paddingCorners[index] - spread);
      // the ring reaches past the padding box by the offset, spread and blur, so its edge never shows
      RectF reach = new RectF(paddingBox);
      float past = Math.abs(x) + Math.abs(y) + Math.abs(spread) + 3 * sigma + 1;
      reach.inset(-past, -past);
      Path ring = new Path();
      ring.setFillType(Path.FillType.EVEN_ODD);
      ring.addRect(reach, Path.Direction.CW);
      if (hole.width() > 0 && hole.height() > 0) ring.addRoundRect(hole, corners, Path.Direction.CW);
      paint.setColor(Color.argb((float) shadow[7], (float) shadow[4], (float) shadow[5], (float) shadow[6]));
      paint.setMaskFilter(sigma > 0.5f ? new BlurMaskFilter((sigma - 0.5f) / 0.57735f, BlurMaskFilter.Blur.NORMAL) : null);
      canvas.drawPath(ring, paint);
    }
    canvas.restoreToCount(restore);
  }

  @Override public void draw(Canvas canvas) {
    if (!shadows.isEmpty()) drawShadows(canvas);
    if (radii == null) {
      super.draw(canvas);
    } else {
      int restore = canvas.save();
      canvas.clipPath(shape);
      super.draw(canvas);
      canvas.restoreToCount(restore);
    }
    if (!shadows.isEmpty()) drawInsetShadows(canvas);
    if (borderPaths != null)
      for (int index = 0; index < borderPaths.length; index++) canvas.drawPath(borderPaths[index], borderPaints[index]);
    if (ringPaint != null) drawRing(canvas);
    if (outlinePaint == null) return;
    float halfStroke = outlinePaint.getStrokeWidth() / 2;
    drawOutline(canvas, outlineOffset + halfStroke);
    if (outlinePaint.getStrokeWidth() < outlineWidth)
      drawOutline(canvas, outlineOffset + outlineWidth - halfStroke);
  }

  private void drawRing(Canvas canvas) {
    RectF outer = borderBox, inner = paddingBox;
    if (inner.width() <= 0 || inner.height() <= 0) {
      // the sides meet, and the shape is the border box itself
      if (radii == null) canvas.drawRect(outer, ringPaint);
      else canvas.drawPath(shape, ringPaint);
    } else if (radii != null) {
      int saved = canvas.save();
      boolean top = inner.top > outer.top, left = inner.left > outer.left;
      boolean right = inner.right < outer.right, bottom = inner.bottom < outer.bottom;
      // both curves cover the edge of a corner without a border by part, which would leave a faint line
      float[] corners = borderCorners;
      if (!top && !left) canvas.clipOutRect(outer.left, outer.top, outer.left + corners[0], outer.top + corners[0]);
      if (!top && !right) canvas.clipOutRect(outer.right - corners[2], outer.top, outer.right, outer.top + corners[2]);
      if (!bottom && !right) canvas.clipOutRect(outer.right - corners[4], outer.bottom - corners[4], outer.right, outer.bottom);
      if (!bottom && !left) canvas.clipOutRect(outer.left, outer.bottom - corners[6], outer.left + corners[6], outer.bottom);
      canvas.drawDoubleRoundRect(outer, corners, inner, paddingCorners, ringPaint);
      canvas.restoreToCount(saved);
    } else {
      if (inner.top > outer.top) canvas.drawRect(outer.left, outer.top, outer.right, inner.top, ringPaint);
      if (inner.left > outer.left) canvas.drawRect(outer.left, inner.top, inner.left, inner.bottom, ringPaint);
      if (inner.right < outer.right) canvas.drawRect(inner.right, inner.top, outer.right, inner.bottom, ringPaint);
      if (inner.bottom < outer.bottom) canvas.drawRect(outer.left, inner.bottom, outer.right, outer.bottom, ringPaint);
    }
  }

  private void drawOutline(Canvas canvas, float outset) {
    RectF contour = new RectF(getBounds());
    contour.inset(-outset, -outset);
    if (contour.isEmpty()) return;
    if (radii == null) {
      canvas.drawRect(contour, outlinePaint);
      return;
    }
    float[] corners = new float[8];
    for (int corner = 0; corner < 4; corner++) {
      float radius = radii[corner] == 0 ? 0 : Math.max(0, radii[corner] + outset);
      corners[corner * 2] = corners[corner * 2 + 1] = radius;
    }
    Path outline = new Path();
    outline.addRoundRect(contour, corners, Path.Direction.CW);
    canvas.drawPath(outline, outlinePaint);
  }

  @Override public void getOutline(Outline outline) {
    if (radii == null) outline.setRect(getBounds());
    else if (radii[0] == radii[1] && radii[0] == radii[2] && radii[0] == radii[3])
      outline.setRoundRect(getBounds(), radii[0]);
    else outline.setConvexPath(shape);
  }
}
