package dev.peach.core;

import android.graphics.Bitmap;
import android.graphics.BlendMode;
import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.ComposeShader;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.RenderEffect;
import android.graphics.RenderNode;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Build;
import android.view.View;
import dev.onejs.onenative.OneNativeBackdrop;
import dev.onejs.onenative.OneNativeBackdropEffect;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Objects;
import java.util.function.IntFunction;

final class PeachBackground extends LayerDrawable {
  private static final int FILL = 1;
  private static final int DASHED = 1;
  private static final int DOTTED = 2;
  private static final int BORDER = 2;
  private static final int DOUBLE = 3;
  private static final int BOX_SHADOW = 7;
  private static final int GRADIENT = 8;
  private static final int CLIP_PATH = 11;
  private static final int GRADIENT_MASK = 12;
  private static final int IMAGE = 15;
  private static final int TEXT_CLIP_PATH = 18;
  private static final int BORDER_IMAGE = 19;
  private static final int RASTER_MASK = 20;
  private static final int BORDER_AREA_MASK = 23;
  private static final int GENERATED_BORDER_IMAGE = 24;
  private static final int BLUR = 100;
  private static final int BACKDROP = 101;
  private static final int TEXT_CLIP = 1 << 8;
  private static final int BORDER_AREA_CLIP = 1 << 9;
  private static final int NEAREST = 1 << 10;
  private static final int BLEND_SHIFT = 11;
  private static final BlendMode[] BLENDS = BlendMode.values();
  private static final int RADIAL = 1;
  private static final int CONIC = 2;
  private static final ArrayList<double[]> NO_SHADOWS = new ArrayList<>(0);
  private static final Paint MASK_PAINT = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
  static { MASK_PAINT.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.DST_IN)); }
  private static native double[] read(long core, long node);
  private static native Bitmap raster(long core, long node, int kind, float density, int[] outBounds, Bitmap previous);
  private final Path shape = new Path();
  private final float[] shapeRadii = new float[8];
  private float[] radii;
  private Paint outlinePaint;
  private float outlineWidth, outlineOffset;
  private int outlineStyle;
  float blurSigma;
  private RectF fadeArea;
  private int fadeAlpha;
  private double[] border;
  // box shadows: x, y, blur sigma, spread, rgba, inset
  private ArrayList<double[]> shadows;
  private Path[] outerShadowPaths;
  private Paint[] outerShadowPaints;
  private Path insetShadowClip;
  private Path[] insetShadowPaths;
  private Paint[] insetShadowPaints;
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
  private Path contentClip;
  private Paint[] borderPaints;
  private final Path clipPath;
  private final Paint maskPaint;
  private final Bitmap maskBitmap;
  private final RectF maskRect;
  private final BorderImageLayer borderImage;
  private final Path textClipPath;
  // the border of an inline box that wraps, line by line
  private final Path lineBorder;
  private final Paint lineBorderPaint;
  private final Bitmap borderAreaMask;
  private final Bitmap borderAreaTextMask;
  private final int fillClipFlags;
  private double[] fillInsets;
  private Path fillClip;
  private final boolean blended;
  private RenderEffect blur;
  OneNativeBackdropEffect backdropEffect;
  OneNativeBackdrop backdrop;

  private static Path decodePath(double[] values, int offset, int length) {
    Path path = new Path();
    if (length < 1) return path;
    path.setFillType(values[offset] != 0 ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
    int i = offset + 1;
    int end = offset + length;
    while (i < end) {
      int verb = (int) values[i++];
      if (verb == 0 && i + 2 <= end) {
        path.moveTo((float) values[i], (float) values[i + 1]);
        i += 2;
      } else if (verb == 1 && i + 2 <= end) {
        path.lineTo((float) values[i], (float) values[i + 1]);
        i += 2;
      } else if (verb == 2 && i + 4 <= end) {
        path.quadTo((float) values[i], (float) values[i + 1],
            (float) values[i + 2], (float) values[i + 3]);
        i += 4;
      } else if (verb == 3 && i + 6 <= end) {
        path.cubicTo((float) values[i], (float) values[i + 1],
            (float) values[i + 2], (float) values[i + 3],
            (float) values[i + 4], (float) values[i + 5]);
        i += 6;
      } else if (verb == 4) {
        path.close();
      } else {
        break;
      }
    }
    return path;
  }

  static PeachBackground updateOrCreate(PeachBackground existing, long core, long node, boolean painted,
                                        float density, IntFunction<PeachImageLoader.Picture> images) {
    double[] layers = painted ? read(core, node) : null;
    double[] border = null;
    ArrayList<double[]> shadows = null;
    ArrayList<Drawable> parsedLayers = null;
    double[] fillInsets = null;
    boolean blended = false;
    boolean hasBorderAreaMask = false;
    int usedBorderMasks = 0;
    Path clipPath = null;
    Paint maskPaint = null;
    Bitmap maskBitmap = null;
    RectF maskRect = null;
    BorderImageLayer borderImage = null;
    Path textClipPath = null;
    Path lineBorder = null;
    Paint lineBorderPaint = null;
    int fillClipFlags = 0;
    float blurSigma = 0;
    ArrayList<double[]> backdropFilters = null;
    float backdropSoftness = 0;
    for (int index = 0; layers != null && index < layers.length;) {
      int flags = (int) layers[index++];
      int length = (int) layers[index++];
      int offset = index;
      index += length;
      int clipFlags = flags & (TEXT_CLIP | BORDER_AREA_CLIP);
      int kind = flags & 255;
      if (kind == FILL) {
        if (length == 4) fillInsets = Arrays.copyOfRange(layers, offset, index);
        fillClipFlags |= clipFlags;
        if ((clipFlags & BORDER_AREA_CLIP) != 0)
          usedBorderMasks |= (clipFlags & TEXT_CLIP) != 0 ? 2 : 1;
        continue;
      }
      if (flags == BORDER && length == 21) {
        border = Arrays.copyOfRange(layers, offset, index);
        continue;
      }
      if (flags == (BORDER | TEXT_CLIP)) {
        lineBorder = decodePath(layers, offset + 4, length - 4);
        lineBorderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        lineBorderPaint.setColor(Color.argb((float) layers[offset + 3], (float) layers[offset],
            (float) layers[offset + 1], (float) layers[offset + 2]));
        continue;
      }
      if (flags == BOX_SHADOW && length == 9) {
        if (shadows == null) shadows = new ArrayList<>();
        shadows.add(Arrays.copyOfRange(layers, offset, index));
        continue;
      }
      if (flags == BLUR && length == 1) {
        blurSigma = (float) layers[offset] * density;
        continue;
      }
      if (flags == BACKDROP) {
        double[] filter = Arrays.copyOfRange(layers, offset, index);
        if (length == 1) {
          float sigma = (float) filter[0] * density;
          if (OneNativeBackdropEffect.blurRadius(sigma) <= 0) continue;
          backdropSoftness = (float) Math.hypot(backdropSoftness, sigma);
        } else {
          float gain = 1, row = 0;
          for (int i = 0; i < 20; i++) {
            row = i % 5 == 4 ? 0 : row + Math.abs((float) filter[i]);
            gain = Math.max(gain, row);
          }
          // a soft edge gets steeper by at most what a row of the matrix adds up to
          backdropSoftness /= gain;
        }
        if (backdropFilters == null) backdropFilters = new ArrayList<>();
        backdropFilters.add(filter);
        continue;
      }
      if (flags == CLIP_PATH) {
        Path next = decodePath(layers, offset, length);
        if (clipPath == null) clipPath = next;
        else clipPath.op(next, Path.Op.INTERSECT);
        continue;
      }
      if (flags == TEXT_CLIP_PATH) {
        textClipPath = decodePath(layers, offset, length);
        continue;
      }
      if (flags == RASTER_MASK) {
        int[] bounds = new int[4];
        maskBitmap = raster(core, node, 1, density, bounds,
            existing != null ? existing.maskBitmap : null);
        if (maskBitmap != null) maskPaint = MASK_PAINT;
        maskRect = new RectF(bounds[0], bounds[1], bounds[0] + bounds[2], bounds[1] + bounds[3]);
        continue;
      }
      if (flags == BORDER_AREA_MASK) {
        hasBorderAreaMask = true;
        continue;
      }
      if ((kind == BORDER_IMAGE || kind == GENERATED_BORDER_IMAGE) && length >= 6) {
        Bitmap bitmap;
        if (kind == GENERATED_BORDER_IMAGE) {
          bitmap = raster(core, node, 0, density, null, null);
        } else {
          PeachImageLoader.Picture picture = images.apply((int) layers[offset + 4]);
          bitmap = picture != null ? picture.bitmap : null;
        }
        if (bitmap != null && length > 6) {
          borderImage = new BorderImageLayer(bitmap, (flags & NEAREST) == 0,
              Arrays.copyOfRange(layers, offset + 6, index));
        }
        continue;
      }
      TileLayer layer = null;
      if (kind == IMAGE) {
        PeachImageLoader.Picture picture = images.apply((int) layers[offset]);
        if (picture != null && picture.bitmap != null) {
          layer = new TileLayer(layers, offset + 1, length == 13 ? offset + 9 : -1,
              picture.bitmap, (flags & NEAREST) == 0, null);
        }
      } else if (kind == GRADIENT_MASK) {
        if (maskRect == null) maskRect = new RectF();
        boolean intersect = layers[offset] == 2;
        if (intersect && maskPaint == null) continue;
        Shader shader = null;
        if (length > 1) {
          maskRect.set(0, 0, (float) layers[offset + 3], (float) layers[offset + 4]);
          shader = new Gradient(layers, offset + 5, length - 5).shader(maskRect.width(), maskRect.height());
        }
        if (shader == null) {
          if (intersect) maskPaint = null;
          continue;
        }
        if (maskPaint == null) {
          maskPaint = new Paint(MASK_PAINT);
        } else {
          shader = new ComposeShader(maskPaint.getShader(), shader,
              intersect ? PorterDuff.Mode.SRC_IN : PorterDuff.Mode.SRC_OVER);
        }
        maskPaint.setShader(shader);
        continue;
      } else if (kind == GRADIENT) {
        Gradient gradient = new Gradient(layers, offset, length);
        layer = new TileLayer(layers, gradient.tile, gradient.clip, null, false, gradient);
      }
      if (layer != null) {
        if (parsedLayers == null) {
          parsedLayers = new ArrayList<>();
          parsedLayers.add(new ColorDrawable());
        }
        parsedLayers.add(layer);
        layer.clipFlags = clipFlags;
        int mode = flags >>> BLEND_SHIFT;
        if (mode != 0) {
          blended = true;
          layer.blend = new Paint();
          layer.blend.setBlendMode(BLENDS[mode]);
        }
        if ((clipFlags & BORDER_AREA_CLIP) != 0)
          usedBorderMasks |= (clipFlags & TEXT_CLIP) != 0 ? 2 : 1;
      }
    }
    Bitmap borderAreaMask = hasBorderAreaMask && (usedBorderMasks & 1) != 0
        ? raster(core, node, 2, density, null, null) : null;
    Bitmap borderAreaTextMask = hasBorderAreaMask && (usedBorderMasks & 2) != 0
        ? raster(core, node, 3, density, null, null) : null;
    ArrayList<double[]> nextShadows = shadows != null ? shadows : NO_SHADOWS;
    boolean hasExtras = clipPath != null || maskRect != null || borderImage != null
        || textClipPath != null || lineBorder != null || borderAreaMask != null || borderAreaTextMask != null
        || fillClipFlags != 0;
    OneNativeBackdropEffect backdropEffect = backdropFilters == null ? null
        : new BackdropFilters(backdropFilters.toArray(new double[0][]), density, backdropSoftness);
    if (parsedLayers == null && !hasExtras && existing != null && !existing.hasTileLayers()) {
      if (!Objects.equals(existing.backdropEffect, backdropEffect)) {
        existing.backdropEffect = backdropEffect;
        existing.invalidateSelf();
      }
      existing.update(border, nextShadows, blurSigma, fillInsets);
      return existing;
    }
    Drawable[] drawables = parsedLayers == null
        ? new Drawable[]{new ColorDrawable()} : parsedLayers.toArray(new Drawable[0]);
    PeachBackground result = new PeachBackground(drawables, border, nextShadows, blurSigma, density,
        clipPath, maskPaint, maskBitmap, maskRect, borderImage, textClipPath, lineBorder, lineBorderPaint, borderAreaMask,
        borderAreaTextMask, fillClipFlags, fillInsets, blended);
    result.backdropEffect = backdropEffect;
    return result;
  }

  private static final class BackdropFilters extends OneNativeBackdropEffect {
    private final double[][] filters;
    private final float density;

    BackdropFilters(double[][] filters, float density, float softness) {
      super(softness);
      this.filters = filters;
      this.density = density;
    }

    @Override public RenderEffect at(float share) {
      RenderEffect effect = null;
      for (double[] filter : filters) {
        RenderEffect next;
        if (filter.length == 1) {
          float radius = OneNativeBackdropEffect.blurRadius((float) filter[0] * density * share);
          if (radius <= 0) continue;
          next = RenderEffect.createBlurEffect(radius, radius, Shader.TileMode.CLAMP);
        } else {
          float[] matrix = new float[20];
          // android color offsets are in bytes, css offsets are normalized.
          for (int i = 0; i < 20; i++) matrix[i] = (float) filter[i] * (i % 5 == 4 ? 255 : 1);
          next = RenderEffect.createColorFilterEffect(new ColorMatrixColorFilter(matrix));
        }
        effect = effect == null ? next : RenderEffect.createChainEffect(next, effect);
      }
      return effect;
    }

    @Override public boolean equals(Object other) {
      return other instanceof BackdropFilters && density == ((BackdropFilters) other).density
          && Arrays.deepEquals(filters, ((BackdropFilters) other).filters);
    }

    @Override public int hashCode() { return Arrays.deepHashCode(filters); }
  }

  private static final class BorderImageLayer {
    private final Bitmap bitmap;
    private final double[] pieces;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Rect src = new Rect();
    private final RectF dst = new RectF();

    BorderImageLayer(Bitmap bitmap, boolean filter, double[] pieces) {
      this.bitmap = bitmap;
      this.pieces = pieces;
      paint.setFilterBitmap(filter);
    }

    void draw(Canvas canvas) {
      int bw = bitmap.getWidth(), bh = bitmap.getHeight();
      if (bw <= 0 || bh <= 0) return;
      for (int i = 0; i + 16 <= pieces.length; i += 16) {
        int sx0 = (int) Math.round(pieces[i] * bw);
        int sy0 = (int) Math.round(pieces[i + 1] * bh);
        int sx1 = (int) Math.round((pieces[i] + pieces[i + 2]) * bw);
        int sy1 = (int) Math.round((pieces[i + 1] + pieces[i + 3]) * bh);
        if (sx1 <= sx0 || sy1 <= sy0) continue;
        src.set(sx0, sy0, sx1, sy1);
        float dx = (float) pieces[i + 4], dy = (float) pieces[i + 5];
        float dw = (float) pieces[i + 6], dh = (float) pieces[i + 7];
        if (dw <= 0 || dh <= 0) continue;
        float firstX = dx + (float) pieces[i + 8] * dw;
        float firstY = dy + (float) pieces[i + 9] * dh;
        float tw = (float) pieces[i + 10] * dw;
        float th = (float) pieces[i + 11] * dh;
        int cols = (int) pieces[i + 12], rows = (int) pieces[i + 13];
        float stepX = (float) pieces[i + 14] * dw;
        float stepY = (float) pieces[i + 15] * dh;
        if (cols <= 0 || rows <= 0 || tw <= 0 || th <= 0) continue;
        int saved = canvas.save();
        canvas.clipRect(dx, dy, dx + dw, dy + dh);
        for (int row = 0; row < rows; row++) {
          float y = firstY + row * stepY;
          for (int col = 0; col < cols; col++) {
            float x = firstX + col * stepX;
            dst.set(x, y, x + tw, y + th);
            canvas.drawBitmap(bitmap, src, dst, paint);
          }
        }
        canvas.restoreToCount(saved);
      }
    }
  }

  private static final class Gradient {
    private final double[] values;
    private final int offset, shape, tile, clip;
    private final int[] colors;
    private final float[] positions;

    Gradient(double[] values, int offset, int length) {
      this.values = values;
      this.offset = offset;
      int count = (int) values[offset + 4];
      int extra = length - 5 - count * 5;
      int end = offset + 5 + count * 5;
      shape = (extra & 1) != 0 ? (int) values[end] : 0;
      tile = (extra & 8) != 0 ? end + (extra & 1) : -1;
      clip = (extra & 4) != 0 ? offset + length - 4 : -1;
      colors = new int[count];
      positions = new float[count];
      int at = offset + 5;
      for (int stop = 0; stop < count; stop++, at += 5) {
        positions[stop] = (float) values[at];
        colors[stop] = Color.argb((float) values[at + 4], (float) values[at + 1],
            (float) values[at + 2], (float) values[at + 3]);
      }
    }

    Shader shader(float width, float height) {
      float x0 = width * (float) values[offset];
      float y0 = height * (float) values[offset + 1];
      float x1 = width * (float) values[offset + 2];
      float y1 = height * (float) values[offset + 3];
      if (colors.length == 1 || (x0 == x1 && y0 == y1)) return null;
      if (shape == 0) return new LinearGradient(x0, y0, x1, y1, colors, positions, Shader.TileMode.CLAMP);
      // the second point gives the radial extent or the direction where the sweep starts.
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
  }

  private static final class TileLayer extends Drawable {
    private final double[] values;
    private final int tile, clip;
    private final Bitmap bitmap;
    private final Gradient gradient;
    private final Paint paint = new Paint();
    private int clipFlags;
    private Paint blend;
    private Path insetClip;
    private final RectF destination = new RectF();
    private float firstX, firstY, tileWidth, tileHeight, stepX, stepY;
    private int columns, rows;

    TileLayer(double[] values, int tile, int clip, Bitmap bitmap, boolean filter, Gradient gradient) {
      this.values = values;
      this.tile = tile;
      this.clip = clip;
      this.bitmap = bitmap;
      this.gradient = gradient;
      paint.setFilterBitmap(filter);
    }

    @Override protected void onBoundsChange(Rect bounds) {
      float width = bounds.width();
      float height = bounds.height();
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
      if (gradient == null) return;
      Shader shader = gradient.shader(tileWidth, tileHeight);
      paint.setColor(shader == null ? gradient.colors[gradient.colors.length - 1] : Color.BLACK);
      paint.setShader(shader);
    }

    @Override public void draw(Canvas canvas) {
      int restore = canvas.save();
      canvas.clipRect(getBounds());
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

  private PeachBackground(Drawable[] layers, double[] border, ArrayList<double[]> shadows,
                          float blurSigma, float density, Path clipPath, Paint maskPaint,
                          Bitmap maskBitmap, RectF maskRect, BorderImageLayer borderImage,
                          Path textClipPath, Path lineBorder, Paint lineBorderPaint,
                          Bitmap borderAreaMask, Bitmap borderAreaTextMask,
                          int fillClipFlags, double[] fillInsets, boolean blended) {
    super(layers);
    this.border = border;
    this.shadows = shadows;
    this.blurSigma = blurSigma;
    this.density = density;
    this.clipPath = clipPath;
    this.maskPaint = maskPaint;
    this.maskBitmap = maskBitmap;
    this.maskRect = maskRect;
    this.borderImage = borderImage;
    this.textClipPath = textClipPath;
    this.lineBorder = lineBorder;
    this.lineBorderPaint = lineBorderPaint;
    this.borderAreaMask = borderAreaMask;
    this.borderAreaTextMask = borderAreaTextMask;
    this.fillClipFlags = fillClipFlags;
    this.fillInsets = fillInsets;
    this.blended = blended;
  }

  boolean hasTileLayers() {
    return getNumberOfLayers() > 1 || clipPath != null || maskRect != null || borderImage != null
        || textClipPath != null || lineBorder != null || borderAreaMask != null || borderAreaTextMask != null
        || fillClipFlags != 0;
  }

  private static PeachBackground from(View view) {
    Drawable bg = view.getBackground();
    if (bg instanceof PeachBackground) return (PeachBackground) bg;
    if (bg instanceof LayerDrawable && ((LayerDrawable) bg).getNumberOfLayers() > 0) {
      Drawable base = ((LayerDrawable) bg).getDrawable(0);
      if (base instanceof PeachBackground) return (PeachBackground) base;
    }
    return null;
  }

  interface Content {
    void drawContent(Canvas canvas);
  }

  boolean clipsContent() { return clipPath != null || maskRect != null; }

  static RenderEffect blurEffect(float sigma) {
    float radius = OneNativeBackdropEffect.blurRadius(sigma);
    return radius > 0 ? RenderEffect.createBlurEffect(radius, radius, Shader.TileMode.DECAL) : null;
  }

  void setFade(RectF area, float opacity) {
    int alpha = Math.round(opacity * 255);
    if (Objects.equals(fadeArea, area) && (area == null || fadeAlpha == alpha)) return;
    fadeArea = area;
    fadeAlpha = alpha;
    invalidateSelf();
  }

  static <T extends View & Content> void drawView(T view, Canvas canvas) {
    PeachBackground bg = from(view);
    if (bg == null || bg.fadeArea == null) {
      drawUnfaded(view, bg, canvas);
      return;
    }
    int scrollX = view.getScrollX(), scrollY = view.getScrollY();
    RectF area = bg.fadeArea;
    int saved = canvas.saveLayerAlpha(area.left + scrollX, area.top + scrollY,
        area.right + scrollX, area.bottom + scrollY, bg.fadeAlpha);
    try {
      drawUnfaded(view, bg, canvas);
    } finally {
      canvas.restoreToCount(saved);
    }
  }

  private static <T extends View & Content> void drawUnfaded(T view, PeachBackground bg, Canvas canvas) {
    if (bg == null || !bg.clipsContent()) {
      view.drawContent(canvas);
      return;
    }
    RenderNode filtered = null;
    if (bg.blurSigma > 0.5f && canvas.isHardwareAccelerated()) {
      // filter before clipping. a scroller can leave its overscroll stretch on the recorded node.
      filtered = new RenderNode("filtered content");
      filtered.setClipToBounds(false);
      filtered.setPosition(0, 0, view.getWidth(), view.getHeight());
      if (bg.blur == null) bg.blur = blurEffect(bg.blurSigma);
      filtered.setRenderEffect(bg.blur);
      Canvas recording = filtered.beginRecording();
      recording.translate(-view.getScrollX(), -view.getScrollY());
      try {
        view.drawContent(recording);
      } finally {
        filtered.endRecording();
      }
    }
    int saved = bg.beginViewDraw(view, canvas);
    try {
      if (filtered == null) view.drawContent(canvas);
      else {
        canvas.translate(view.getScrollX(), view.getScrollY());
        canvas.drawRenderNode(filtered);
        canvas.translate(-view.getScrollX(), -view.getScrollY());
      }
    } finally {
      bg.endViewDraw(view, canvas, saved);
    }
  }

  private int beginViewDraw(View view, Canvas canvas) {
    int scrollX = view.getScrollX(), scrollY = view.getScrollY();
    if (maskRect != null) {
      if (maskPaint == null || maskRect.isEmpty()) {
        int saved = canvas.save();
        canvas.clipRect(0, 0, 0, 0);
        return saved;
      }
      float left = Math.min(0, maskRect.left) + scrollX;
      float top = Math.min(0, maskRect.top) + scrollY;
      float right = Math.max(view.getWidth(), maskRect.right) + scrollX;
      float bottom = Math.max(view.getHeight(), maskRect.bottom) + scrollY;
      int saved = canvas.saveLayer(left, top, right, bottom, null);
      canvas.translate(scrollX, scrollY);
      if (clipPath != null) canvas.clipPath(clipPath);
      canvas.clipRect(maskRect);
      canvas.translate(-scrollX, -scrollY);
      return saved;
    }
    int saved = canvas.save();
    canvas.translate(scrollX, scrollY);
    canvas.clipPath(clipPath);
    canvas.translate(-scrollX, -scrollY);
    return saved;
  }

  private void endViewDraw(View view, Canvas canvas, int saved) {
    if (maskPaint != null && !maskRect.isEmpty()) {
      int scrollX = view.getScrollX(), scrollY = view.getScrollY();
      canvas.translate(scrollX, scrollY);
      // dst-in must cover the whole clip, including the transparent edge of a fractional box.
      if (maskBitmap == null) canvas.drawPaint(maskPaint);
      else canvas.drawBitmap(maskBitmap, null, maskRect, maskPaint);
      canvas.translate(-scrollX, -scrollY);
    }
    canvas.restoreToCount(saved);
  }

  private static boolean sameShadows(ArrayList<double[]> a, ArrayList<double[]> b) {
    if (a == b) return true;
    if (a.size() != b.size()) return false;
    for (int i = 0; i < a.size(); i++)
      if (!Arrays.equals(a.get(i), b.get(i))) return false;
    return true;
  }

  private static int borderSideColor(double[] spec, int side) {
    int at = 4 + side * 4;
    return Color.argb((float) spec[at + 3], (float) spec[at], (float) spec[at + 1], (float) spec[at + 2]);
  }

  private void update(double[] nextBorder, ArrayList<double[]> nextShadows, float nextBlur, double[] nextInsets) {
    blurSigma = nextBlur;
    boolean same = sameShadows(shadows, nextShadows) && Arrays.equals(fillInsets, nextInsets);
    if (same && Arrays.equals(border, nextBorder)) return;
    if (same && ringPaint != null && border != null && nextBorder != null
        && border[20] == 0 && nextBorder[20] == 0
        && border[0] == nextBorder[0] && border[1] == nextBorder[1]
        && border[2] == nextBorder[2] && border[3] == nextBorder[3]) {
      int shown = 0;
      while (shown < 3 && nextBorder[shown] <= 0) shown++;
      int nextColor = borderSideColor(nextBorder, shown);
      boolean sameColor = true;
      for (int side = shown + 1; side < 4; side++)
        sameColor &= nextBorder[side] <= 0 || borderSideColor(nextBorder, side) == nextColor;
      if (sameColor) {
        border = nextBorder;
        if (fillInsets != null && (Color.alpha(nextColor) == 255) != (Color.alpha(ringPaint.getColor()) == 255))
          fillClip = insetClip(getBounds(), fillInsets, 0);
        ringPaint.setColor(nextColor);
        invalidateSelf();
        return;
      }
    }
    border = nextBorder;
    fillInsets = nextInsets;
    shadows = nextShadows;
    updateBorder(getBounds());
    invalidateSelf();
  }

  void setColor(int color) {
    ColorDrawable fill = (ColorDrawable) getDrawable(0);
    if (fill.getColor() != color) fill.setColor(color);
  }

  @Override public int getOpacity() {
    return fillInsets != null || fillClipFlags != 0 || radii != null ? PixelFormat.TRANSLUCENT : super.getOpacity();
  }

  boolean setRadii(float[] next, float density) {
    if (next != null) for (int i = 0; i < 4; i++) next[i] *= density;
    if (Arrays.equals(radii, next)) return false;
    radii = next;
    updateShape(getBounds());
    invalidateSelf();
    return true;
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
    if (radii != null) {
      borderBox.set(bounds);
      for (int corner = 0; corner < 4; corner++)
        shapeRadii[corner * 2] = shapeRadii[corner * 2 + 1] = radii[corner];
      shape.addRoundRect(borderBox, shapeRadii, Path.Direction.CW);
    }
    updateBorder(bounds);
  }

  private static void innerCorners(float[] outer, float[] widths, float[] inner) {
    for (int corner = 0; corner < 4; corner++) {
      inner[corner * 2] = Math.max(0, outer[corner * 2] - widths[corner == 0 || corner == 3 ? 3 : 1]);
      inner[corner * 2 + 1] = Math.max(0, outer[corner * 2 + 1] - widths[corner < 2 ? 0 : 2]);
    }
  }

  private Path insetClip(Rect bounds, double[] values, int at) {
    float[] edges = new float[4];
    for (int side = 0; side < 4; side++) {
      float edge = (float) values[at + side] * ((side & 1) == 0 ? bounds.height() : bounds.width());
      // overlap an opaque curved border by a pixel so two antialiased edges leave no seam
      if (radii != null && border != null && border[20] == 0 && border[7 + side * 4] >= 1
          && edge >= 1 && Math.abs(edge - border[side] * density) < 0.5f) edge--;
      edges[side] = edge;
    }
    Path path = new Path();
    RectF box = new RectF(bounds.left + edges[3], bounds.top + edges[0],
        bounds.right - edges[1], bounds.bottom - edges[2]);
    if (!box.isEmpty()) {
      if (radii == null) path.addRect(box, Path.Direction.CW);
      else {
        float[] corners = new float[8];
        innerCorners(borderCorners, edges, corners);
        path.addRoundRect(box, corners, Path.Direction.CW);
      }
    }
    return path;
  }

  private void updateBorder(Rect bounds) {
    borderPaths = null;
    borderPaints = null;
    ringPaint = null;
    contentClip = null;
    paddingBox.setEmpty();
    outerShadowPaths = null;
    outerShadowPaints = null;
    insetShadowClip = null;
    insetShadowPaths = null;
    insetShadowPaints = null;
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
    innerCorners(corners, widths, paddingCorners);
    fillClip = fillInsets == null ? null : insetClip(bounds, fillInsets, 0);
    for (int index = 1; index < getNumberOfLayers(); index++) {
      TileLayer layer = (TileLayer) getDrawable(index);
      if (layer.clip >= 0) layer.insetClip = insetClip(bounds, layer.values, layer.clip);
    }
    updateShadows(bounds);
    if (border == null) return;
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
    ring.op(contentClip(), Path.Op.DIFFERENCE);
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

  private void updateShadows(Rect bounds) {
    if (shadows.isEmpty()) return;
    ArrayList<Path> outerPaths = null;
    ArrayList<Paint> outerPaints = null;
    ArrayList<Path> insetPaths = null;
    ArrayList<Paint> insetPaints = null;
    RectF rect = new RectF();
    RectF reach = new RectF();
    float[] corners = new float[8];
    for (double[] shadow : shadows) {
      float x = (float) shadow[0] * density, y = (float) shadow[1] * density;
      float sigma = (float) shadow[2] * density;
      float spread = (float) shadow[3] * density;
      Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
      paint.setColor(Color.argb((float) shadow[7], (float) shadow[4], (float) shadow[5], (float) shadow[6]));
      // skia turns a mask filter's radius into the sigma 0.57735 * radius + 0.5
      if (sigma > 0.5f)
        paint.setMaskFilter(new BlurMaskFilter((sigma - 0.5f) / 0.57735f, BlurMaskFilter.Blur.NORMAL));
      if (shadow[8] == 0) {
        rect.set(bounds);
        rect.offset(x, y);
        rect.inset(-spread, -spread);
        Arrays.fill(corners, 0);
        if (radii != null) for (int corner = 0; corner < 4; corner++)
          corners[corner * 2] = corners[corner * 2 + 1] = radii[corner] == 0 ? 0 : Math.max(0, radii[corner] + spread);
        Path path = new Path();
        path.addRoundRect(rect, corners, Path.Direction.CW);
        if (outerPaths == null) {
          outerPaths = new ArrayList<>();
          outerPaints = new ArrayList<>();
        }
        outerPaths.add(path);
        outerPaints.add(paint);
      } else if (!paddingBox.isEmpty()) {
        rect.set(paddingBox);
        rect.offset(x, y);
        rect.inset(spread, spread);
        for (int index = 0; index < 8; index++)
          corners[index] = paddingCorners[index] == 0 ? 0 : Math.max(0, paddingCorners[index] - spread);
        // the ring reaches past the padding box by the offset, spread and blur, so its edge never shows
        reach.set(paddingBox);
        float past = Math.abs(x) + Math.abs(y) + Math.abs(spread) + 3 * sigma + 1;
        reach.inset(-past, -past);
        Path ring = new Path();
        ring.setFillType(Path.FillType.EVEN_ODD);
        ring.addRect(reach, Path.Direction.CW);
        if (rect.width() > 0 && rect.height() > 0) ring.addRoundRect(rect, corners, Path.Direction.CW);
        if (insetPaths == null) {
          insetPaths = new ArrayList<>();
          insetPaints = new ArrayList<>();
        }
        insetPaths.add(ring);
        insetPaints.add(paint);
      }
    }
    if (outerPaths != null) {
      outerShadowPaths = outerPaths.toArray(new Path[0]);
      outerShadowPaints = outerPaints.toArray(new Paint[0]);
    }
    if (insetPaths != null) {
      insetShadowClip = new Path();
      insetShadowClip.addRoundRect(paddingBox, paddingCorners, Path.Direction.CW);
      insetShadowPaths = insetPaths.toArray(new Path[0]);
      insetShadowPaints = insetPaints.toArray(new Paint[0]);
    }
  }

  // a box shadow draws outside its box only, as css clips it there
  private void drawShadows(Canvas canvas) {
    if (outerShadowPaths == null) return;
    int restore = canvas.save();
    if (radii == null) canvas.clipOutRect(getBounds());
    else canvas.clipOutPath(shape);
    for (int index = 0; index < outerShadowPaths.length; index++)
      canvas.drawPath(outerShadowPaths[index], outerShadowPaints[index]);
    canvas.restoreToCount(restore);
  }

  // an inset shadow draws inside the padding box, around its box moved by the offset and
  // shrunk by the spread, over the background and under the border
  private void drawInsetShadows(Canvas canvas) {
    if (insetShadowPaths == null) return;
    int restore = canvas.save();
    canvas.clipPath(insetShadowClip);
    for (int index = 0; index < insetShadowPaths.length; index++)
      canvas.drawPath(insetShadowPaths[index], insetShadowPaints[index]);
    canvas.restoreToCount(restore);
  }

  @Override public void draw(Canvas canvas) {
    if (!shadows.isEmpty()) drawShadows(canvas);
    Rect bounds = getBounds();
    if (backdrop != null) {
      int saved = canvas.save();
      if (radii != null) canvas.clipPath(shape);
      else canvas.clipRect(bounds);
      canvas.translate(bounds.left, bounds.top);
      backdrop.draw(canvas);
      canvas.restoreToCount(saved);
    }
    int restore = 0;
    if (blended) {
      // background blends see only the layers of this box, including its own color
      restore = canvas.save();
      if (radii != null) canvas.clipPath(shape);
      canvas.saveLayer(bounds.left, bounds.top, bounds.right, bounds.bottom, null);
    }
    Drawable fill = getDrawable(0);
    if (fill.getAlpha() != 0) drawLayer(canvas, fill, fillClipFlags, fillClip, null);
    for (int index = 1; index < getNumberOfLayers(); index++) {
      TileLayer layer = (TileLayer) getDrawable(index);
      drawLayer(canvas, layer, layer.clipFlags, layer.insetClip, layer.blend);
    }
    if (blended) canvas.restoreToCount(restore);
    if (!shadows.isEmpty()) drawInsetShadows(canvas);
    if (borderImage != null) borderImage.draw(canvas);
    if (borderPaths != null)
      for (int index = 0; index < borderPaths.length; index++) canvas.drawPath(borderPaths[index], borderPaints[index]);
    if (ringPaint != null) drawRing(canvas);
    if (lineBorder != null) canvas.drawPath(lineBorder, lineBorderPaint);
    if (outlinePaint == null) return;
    float halfStroke = outlinePaint.getStrokeWidth() / 2;
    drawOutline(canvas, outlineOffset + halfStroke);
    if (outlinePaint.getStrokeWidth() < outlineWidth)
      drawOutline(canvas, outlineOffset + outlineWidth - halfStroke);
  }

  private void drawLayer(Canvas canvas, Drawable layer, int flags, Path inner, Paint blend) {
    Path clip = inner;
    Bitmap mask = null;
    if (flags == TEXT_CLIP) {
      if (textClipPath == null) return;
      clip = textClipPath;
    } else if ((flags & BORDER_AREA_CLIP) != 0) {
      mask = flags == BORDER_AREA_CLIP ? borderAreaMask : borderAreaTextMask;
      if (mask == null) return;
    } else if (clip == null && radii != null && !blended) clip = shape;
    if (clip == null && mask == null && blend == null) {
      layer.draw(canvas);
      return;
    }
    Rect bounds = getBounds();
    int restore = mask != null || blend != null
        ? canvas.saveLayer(bounds.left, bounds.top, bounds.right, bounds.bottom, blend) : canvas.save();
    if (clip != null) canvas.clipPath(clip);
    layer.draw(canvas);
    if (mask != null) canvas.drawBitmap(mask, null, bounds, MASK_PAINT);
    canvas.restoreToCount(restore);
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

  private boolean sameRadii() {
    return radii == null || radii[0] == radii[1] && radii[0] == radii[2] && radii[0] == radii[3];
  }

  // a view clipped to its outline loses the css outline drawn around it, and before android 13
  // a view can't clip to corners that differ
  boolean clipsView() {
    return outlinePaint == null && (sameRadii() || Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU);
  }

  // the padding box, which clipped content stays inside. null where clipping the view does it
  Path contentClip() {
    if (border == null && clipsView()) return null;
    if (contentClip == null) {
      contentClip = new Path();
      if (paddingBox.width() > 0 && paddingBox.height() > 0)
        contentClip.addRoundRect(paddingBox, paddingCorners, Path.Direction.CW);
    }
    return contentClip;
  }

  Path shape() {
    return shape;
  }

  @Override public void getOutline(Outline outline) {
    if (radii == null) outline.setRect(getBounds());
    else if (sameRadii()) outline.setRoundRect(getBounds(), radii[0]);
    else outline.setConvexPath(shape);
  }
}
