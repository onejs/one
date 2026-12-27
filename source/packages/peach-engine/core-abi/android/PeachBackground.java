package dev.peach.core;

import android.graphics.Bitmap;
import android.graphics.BlendMode;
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
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.RecordingCanvas;
import android.graphics.RenderEffect;
import android.graphics.RenderNode;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.view.View;
import java.util.ArrayList;
import java.util.Arrays;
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
  private static final int IMAGE = 15;
  private static final int TEXT_CLIP_PATH = 18;
  private static final int BORDER_IMAGE = 19;
  private static final int RASTER_MASK = 20;
  private static final int BORDER_AREA_MASK = 23;
  private static final int GENERATED_BORDER_IMAGE = 24;
  private static final int LAYER_BLEND = 26;
  private static final int BLUR = 100;
  private static final int TEXT_CLIP = 1 << 8;
  private static final int BORDER_AREA_CLIP = 1 << 9;
  private static final int NEAREST = 1 << 10;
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
  // the padding box a border leaves, which clipped content stays inside
  Path contentClip;
  private Paint[] borderPaints;
  private final Path clipPath;
  private final boolean hasMask;
  private final Bitmap maskBitmap;
  private final RectF maskRect;
  private final BorderImageLayer borderImage;
  private final Path textClipPath;
  private final Bitmap borderAreaMask;
  private final Bitmap borderAreaTextMask;
  private final int fillClipFlags;
  // where a color that ends inside its box ends, and where each layer does
  private InnerBox fillBox;
  private final InnerBox[] innerBoxes;
  // the layers mix with each other and with the color, never with what stands behind the box
  private final boolean blended;
  // the color is drawn as the first of the layers, through its own clip
  private final boolean ordered;
  private final TileLayer[] orderedLayers;
  private final int[] layerClips;
  private int fillColor;
  private Paint clippedFillPaint;
  private Paint blendPaint;
  private RenderNode blurred;
  private RenderEffect blur;
  Canvas content;
  private int saved;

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
    ArrayList<TileLayer> parsedLayers = null;
    ArrayList<Integer> parsedClips = null;
    boolean hasClippedLayer = false;
    boolean hasBorderAreaMask = false;
    int usedBorderMasks = 0;
    Path clipPath = null;
    boolean hasMask = false;
    Bitmap maskBitmap = null;
    RectF maskRect = null;
    BorderImageLayer borderImage = null;
    Path textClipPath = null;
    int fillClipFlags = 0;
    InnerBox fillBox = null;
    ArrayList<InnerBox> innerBoxes = null;
    boolean blended = false;
    BlendMode blend = null;
    float blurSigma = 0;
    for (int index = 0; layers != null && index < layers.length;) {
      int flags = (int) layers[index++];
      int length = (int) layers[index++];
      int offset = index;
      index += length;
      int clipFlags = flags & (TEXT_CLIP | BORDER_AREA_CLIP);
      int kind = flags & ~(TEXT_CLIP | BORDER_AREA_CLIP | NEAREST);
      if (kind == FILL) {
        fillClipFlags |= clipFlags;
        if (length == 4) {
          fillBox = new InnerBox(layers, offset);
        }
        if ((clipFlags & BORDER_AREA_CLIP) != 0)
          usedBorderMasks |= (clipFlags & TEXT_CLIP) != 0 ? 2 : 1;
        continue;
      }
      if (flags == BORDER && length == 21) {
        border = Arrays.copyOfRange(layers, offset, index);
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
        hasMask = true;
        int[] bounds = new int[4];
        maskBitmap = raster(core, node, 1, density, bounds,
            existing != null && existing.hasMask ? existing.maskBitmap : null);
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
      if (kind == LAYER_BLEND) {
        // skia and android keep the modes in one order
        blend = BlendMode.values()[(int) layers[offset]];
        blended |= blend != BlendMode.SRC_OVER;
        continue;
      }
      TileLayer layer = null;
      InnerBox inner = null;
      if (kind == IMAGE) {
        PeachImageLoader.Picture picture = images.apply((int) layers[offset]);
        if (picture != null && picture.bitmap != null) {
          if (length == 13) inner = new InnerBox(layers, offset + 9);
          layer = new TileLayer(layers, offset + 1, inner,
              picture.bitmap, (flags & NEAREST) == 0, null, null, -1, 0);
        }
      } else if (kind == GRADIENT) {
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
        if ((extra & 4) != 0) inner = new InnerBox(layers, index - 4);
        layer = new TileLayer(layers, (extra & 8) != 0 ? stopOffset + (extra & 1) : -1,
            inner, null, false, colors, positions, offset, shape);
      }
      if (layer != null) {
        layer.blend = blend;
        if (parsedLayers == null) {
          parsedLayers = new ArrayList<>();
          parsedClips = new ArrayList<>();
        }
        parsedLayers.add(layer);
        parsedClips.add(clipFlags);
        if (inner != null) {
          if (innerBoxes == null) innerBoxes = new ArrayList<>();
          innerBoxes.add(inner);
        }
        if (clipFlags != 0) {
          hasClippedLayer = true;
          if ((clipFlags & BORDER_AREA_CLIP) != 0)
            usedBorderMasks |= (clipFlags & TEXT_CLIP) != 0 ? 2 : 1;
        }
      }
    }
    Bitmap borderAreaMask = hasBorderAreaMask && (usedBorderMasks & 1) != 0
        ? raster(core, node, 2, density, null, null) : null;
    Bitmap borderAreaTextMask = hasBorderAreaMask && (usedBorderMasks & 2) != 0
        ? raster(core, node, 3, density, null, null) : null;
    ArrayList<double[]> nextShadows = shadows != null ? shadows : NO_SHADOWS;
    boolean useOrdered = fillClipFlags != 0 || hasClippedLayer || blended;
    boolean hasExtras = clipPath != null || hasMask || borderImage != null
        || textClipPath != null || borderAreaMask != null || borderAreaTextMask != null || useOrdered;
    if (parsedLayers == null && !hasExtras && existing != null && !existing.hasTileLayers()) {
      existing.update(border, nextShadows, blurSigma, fillBox);
      return existing;
    }
    Drawable[] drawables;
    TileLayer[] orderedLayers = null;
    int[] layerClips = null;
    if (useOrdered) {
      drawables = new Drawable[] {new ColorDrawable()};
      if (parsedLayers != null) {
        orderedLayers = parsedLayers.toArray(new TileLayer[0]);
        layerClips = new int[parsedClips.size()];
        for (int i = 0; i < layerClips.length; i++) layerClips[i] = parsedClips.get(i);
      }
    } else if (parsedLayers != null) {
      drawables = new Drawable[parsedLayers.size() + 1];
      drawables[0] = new ColorDrawable();
      for (int i = 0; i < parsedLayers.size(); i++) drawables[i + 1] = parsedLayers.get(i);
    } else {
      drawables = new Drawable[] {new ColorDrawable()};
    }
    return new PeachBackground(drawables, border, nextShadows, blurSigma, density,
        clipPath, hasMask, maskBitmap, maskRect, borderImage, textClipPath, borderAreaMask,
        borderAreaTextMask, fillClipFlags, fillBox,
        innerBoxes != null ? innerBoxes.toArray(new InnerBox[0]) : null, blended, useOrdered,
        orderedLayers, layerClips);
  }

  // the corners a box keeps once its edges are taken off
  private static void innerCorners(float[] corners, float top, float right, float bottom, float left, float[] inner) {
    for (int corner = 0; corner < 4; corner++) {
      inner[corner * 2] = Math.max(0, corners[corner * 2] - (corner == 0 || corner == 3 ? left : right));
      inner[corner * 2 + 1] = Math.max(0, corners[corner * 2 + 1] - (corner < 2 ? top : bottom));
    }
  }

  // the padding or the content box a layer is clipped to, by the edges the core gives as parts of the box
  private static final class InnerBox {
    private final double[] values;
    private final int edges;
    private final RectF box = new RectF();
    private Path round;

    InnerBox(double[] values, int edges) {
      this.values = values;
      this.edges = edges;
    }

    boolean sameEdges(InnerBox other) {
      if (other == null) return false;
      for (int edge = 0; edge < 4; edge++)
        if (values[edges + edge] != other.values[other.edges + edge]) return false;
      return true;
    }

    // `border` is one of solid lines around round corners, or null
    void update(Rect bounds, float[] corners, boolean rounded, double[] border, float density) {
      float top = edge(0, bounds.height(), border, density), right = edge(1, bounds.width(), border, density);
      float bottom = edge(2, bounds.height(), border, density), left = edge(3, bounds.width(), border, density);
      box.set(bounds.left + left, bounds.top + top,
          Math.max(bounds.left + left, bounds.right - right), Math.max(bounds.top + top, bounds.bottom - bottom));
      round = null;
      if (!rounded) return;
      float[] inner = new float[8];
      innerCorners(corners, top, right, bottom, left, inner);
      round = new Path();
      round.addRoundRect(box, inner, Path.Direction.CW);
    }

    // an edge at an opaque border goes on for a pixel under it. two smooth curves that only met would let through what
    // stands behind the box
    private float edge(int side, int length, double[] border, float density) {
      float edge = length * (float) values[edges + side];
      boolean covered = border != null && edge >= 1 && border[7 + side * 4] >= 1
          && Math.abs(edge - (float) border[side] * density) < 0.5f;
      return covered ? edge - 1 : edge;
    }

    void clip(Canvas canvas) {
      if (round != null) canvas.clipPath(round);
      else canvas.clipRect(box);
    }

    void fill(Canvas canvas, Paint paint) {
      if (round != null) canvas.drawPath(round, paint);
      else canvas.drawRect(box, paint);
    }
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

  private static final class TileLayer extends Drawable {
    private final double[] values;
    private final int tile, gradient, shape;
    private final InnerBox inner;
    private final Bitmap bitmap;
    private final int[] colors;
    private final float[] positions;
    private final Paint paint = new Paint();
    private BlendMode blend;
    private final RectF destination = new RectF();
    private float firstX, firstY, tileWidth, tileHeight, stepX, stepY;
    private int columns, rows;

    TileLayer(double[] values, int tile, InnerBox inner, Bitmap bitmap, boolean filter,
              int[] colors, float[] positions, int gradient, int shape) {
      this.values = values;
      this.tile = tile;
      this.inner = inner;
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
      if (inner != null) inner.clip(canvas);
      else canvas.clipRect(getBounds());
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
                          float blurSigma, float density, Path clipPath, boolean hasMask,
                          Bitmap maskBitmap, RectF maskRect, BorderImageLayer borderImage,
                          Path textClipPath, Bitmap borderAreaMask, Bitmap borderAreaTextMask,
                          int fillClipFlags, InnerBox fillBox, InnerBox[] innerBoxes, boolean blended,
                          boolean ordered, TileLayer[] orderedLayers, int[] layerClips) {
    super(layers);
    this.border = border;
    this.shadows = shadows;
    this.blurSigma = blurSigma;
    this.density = density;
    this.clipPath = clipPath;
    this.hasMask = hasMask;
    this.maskBitmap = maskBitmap;
    this.maskRect = maskRect;
    this.borderImage = borderImage;
    this.textClipPath = textClipPath;
    this.borderAreaMask = borderAreaMask;
    this.borderAreaTextMask = borderAreaTextMask;
    this.fillClipFlags = fillClipFlags;
    this.fillBox = fillBox;
    this.innerBoxes = innerBoxes;
    this.blended = blended;
    this.ordered = ordered;
    this.orderedLayers = orderedLayers;
    this.layerClips = layerClips;
  }

  boolean hasTileLayers() {
    return getNumberOfLayers() > 1 || clipPath != null || hasMask || borderImage != null
        || textClipPath != null || borderAreaMask != null || borderAreaTextMask != null
        || ordered;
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

  // css blurs a box and then clips and masks it, where a view's effect runs over what its canvas has cut
  boolean cutsBlur(View view) { return blurSigma > 0.5f && (clipPath != null || hasMask) && view instanceof Cut; }

  // a view whose draw goes through beginDraw and endDraw. any other is neither clipped nor masked
  interface Cut {}

  static RenderEffect blurEffect(float sigma) {
    // hwui turns a blur effect's radius into the sigma 0.57735 * radius + 0.5
    float radius = (sigma - 0.5f) / 0.57735f;
    return sigma > 0.5f ? RenderEffect.createBlurEffect(radius, radius, Shader.TileMode.DECAL) : null;
  }

  // what cuts the view, which draws on `content` until endDraw, or null where nothing does
  static PeachBackground beginDraw(View view, Canvas canvas) {
    PeachBackground bg = from(view);
    if (bg == null || (bg.clipPath == null && !bg.hasMask)) return null;
    if (bg.cutsBlur(view) && canvas.isHardwareAccelerated()) bg.content = bg.beginBlur(view);
    else {
      bg.saved = bg.cut(view, canvas);
      bg.content = canvas;
    }
    return bg;
  }

  void endDraw(View view, Canvas canvas) {
    if (content != canvas) {
      blurred.endRecording();
      saved = cut(view, canvas);
      canvas.translate(view.getScrollX(), view.getScrollY());
      canvas.drawRenderNode(blurred);
      blurred = null;
      canvas.translate(-view.getScrollX(), -view.getScrollY());
    }
    content = null;
    endViewDraw(view, canvas, saved);
  }

  private RecordingCanvas beginBlur(View view) {
    // a new one each time, since the stretch of a scroller pulled past its end stays on the node it was drawn on
    blurred = new RenderNode("blurred box");
    blurred.setClipToBounds(false);
    if (blur == null) blur = blurEffect(blurSigma);
    blurred.setRenderEffect(blur);
    blurred.setPosition(0, 0, view.getWidth(), view.getHeight());
    RecordingCanvas recorded = blurred.beginRecording();
    recorded.translate(-view.getScrollX(), -view.getScrollY());
    return recorded;
  }

  private int cut(View view, Canvas canvas) {
    int scrollX = view.getScrollX(), scrollY = view.getScrollY();
    if (hasMask) {
      if (maskBitmap == null || maskRect == null || maskRect.isEmpty()) {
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
    if (hasMask && maskBitmap != null && maskRect != null && !maskRect.isEmpty()) {
      int scrollX = view.getScrollX(), scrollY = view.getScrollY();
      canvas.translate(scrollX, scrollY);
      canvas.drawBitmap(maskBitmap, null, maskRect, MASK_PAINT);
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

  private void update(double[] nextBorder, ArrayList<double[]> nextShadows, float nextBlur, InnerBox nextFill) {
    if (blurSigma != nextBlur) blur = null;
    blurSigma = nextBlur;
    boolean restSame = sameShadows(shadows, nextShadows)
        && (nextFill == null ? fillBox == null : nextFill.sameEdges(fillBox));
    if (restSame && Arrays.equals(border, nextBorder)) return;
    if (restSame && ringPaint != null && border != null && nextBorder != null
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
        boolean covers = Color.alpha(nextColor) == 255, covered = Color.alpha(ringPaint.getColor()) == 255;
        ringPaint.setColor(nextColor);
        if (fillBox != null && covers != covered) updateInnerBoxes(getBounds());
        invalidateSelf();
        return;
      }
    }
    border = nextBorder;
    shadows = nextShadows;
    fillBox = nextFill;
    updateBorder(getBounds());
    updateInnerBoxes(getBounds());
    invalidateSelf();
  }

  void setColor(int color) {
    boolean drawsColor = ordered || fillBox != null;
    if (drawsColor && fillColor != color) invalidateSelf();
    fillColor = color;
    ColorDrawable fill = (ColorDrawable) getDrawable(0);
    int base = drawsColor ? Color.TRANSPARENT : color;
    if (fill.getColor() != base) fill.setColor(base);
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
    if (orderedLayers != null) for (Drawable layer : orderedLayers) layer.setBounds(bounds);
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
    updateInnerBoxes(bounds);
  }

  private void updateInnerBoxes(Rect bounds) {
    if (bounds.isEmpty()) return;
    double[] solid = radii != null && border != null && border[20] == 0 ? border : null;
    if (fillBox != null) fillBox.update(bounds, borderCorners, radii != null, solid, density);
    if (innerBoxes != null)
      for (InnerBox box : innerBoxes) box.update(bounds, borderCorners, radii != null, solid, density);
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
    innerCorners(corners, widths[0], widths[1], widths[2], widths[3], paddingCorners);
    updateShadows(bounds);
    if (border == null) return;
    contentClip = new Path();
    if (inner.width() > 0 && inner.height() > 0)
      contentClip.addRoundRect(inner, paddingCorners, Path.Direction.CW);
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
    if (!ordered) {
      // it lies within the shape, below the layers
      if (fillBox != null && Color.alpha(fillColor) != 0) drawBackgroundEntry(canvas, null, getBounds());
      if (radii == null) {
        super.draw(canvas);
      } else {
        int restore = canvas.save();
        canvas.clipPath(shape);
        super.draw(canvas);
        canvas.restoreToCount(restore);
      }
    } else {
      Rect bounds = getBounds();
      int restore = canvas.getSaveCount();
      if (blended) {
        canvas.save();
        // the corners cut the finished blend
        if (radii != null) canvas.clipPath(shape);
        canvas.saveLayer(bounds.left, bounds.top, bounds.right, bounds.bottom, null);
      }
      if (Color.alpha(fillColor) != 0) drawClipped(canvas, fillClipFlags, null);
      if (orderedLayers != null) {
        for (int index = 0; index < orderedLayers.length; index++) {
          TileLayer layer = orderedLayers[index];
          int mixed = canvas.getSaveCount();
          if (blended && layer.blend != BlendMode.SRC_OVER) {
            if (blendPaint == null) blendPaint = new Paint();
            blendPaint.setBlendMode(layer.blend);
            canvas.saveLayer(bounds.left, bounds.top, bounds.right, bounds.bottom, blendPaint);
          }
          drawClipped(canvas, layerClips[index], layer);
          canvas.restoreToCount(mixed);
        }
      }
      canvas.restoreToCount(restore);
    }
    if (!shadows.isEmpty()) drawInsetShadows(canvas);
    if (borderImage != null) borderImage.draw(canvas);
    if (borderPaths != null)
      for (int index = 0; index < borderPaths.length; index++) canvas.drawPath(borderPaths[index], borderPaints[index]);
    if (ringPaint != null) drawRing(canvas);
    if (outlinePaint == null) return;
    float halfStroke = outlinePaint.getStrokeWidth() / 2;
    drawOutline(canvas, outlineOffset + halfStroke);
    if (outlinePaint.getStrokeWidth() < outlineWidth)
      drawOutline(canvas, outlineOffset + outlineWidth - halfStroke);
  }

  private void drawClipped(Canvas canvas, int clip, Drawable layer) {
    Rect bounds = getBounds();
    if (clip == 0) {
      // the box a clipped color fills lies within the shape
      if (radii == null || blended || (layer == null && fillBox != null)) {
        drawBackgroundEntry(canvas, layer, bounds);
      } else {
        int restore = canvas.save();
        canvas.clipPath(shape);
        drawBackgroundEntry(canvas, layer, bounds);
        canvas.restoreToCount(restore);
      }
      return;
    }
    if (clip == TEXT_CLIP) {
      if (textClipPath == null) return;
      int restore = canvas.save();
      canvas.clipPath(textClipPath);
      drawBackgroundEntry(canvas, layer, bounds);
      canvas.restoreToCount(restore);
      return;
    }
    Bitmap mask = clip == BORDER_AREA_CLIP ? borderAreaMask : borderAreaTextMask;
    if (mask == null || bounds.isEmpty()) return;
    int restore = canvas.saveLayer(bounds.left, bounds.top, bounds.right, bounds.bottom, null);
    drawBackgroundEntry(canvas, layer, bounds);
    canvas.drawBitmap(mask, null, bounds, MASK_PAINT);
    canvas.restoreToCount(restore);
  }

  private void drawBackgroundEntry(Canvas canvas, Drawable layer, Rect bounds) {
    if (layer != null) {
      layer.draw(canvas);
      return;
    }
    if (clippedFillPaint == null) clippedFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    clippedFillPaint.setColor(fillColor);
    if (fillBox != null) fillBox.fill(canvas, clippedFillPaint);
    else canvas.drawRect(bounds, clippedFillPaint);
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
