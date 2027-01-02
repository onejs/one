package dev.peach.core;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.Shader;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.widget.HorizontalScrollView;
import android.widget.ScrollView;
import dev.onejs.onenative.OneNativeBackdropGroup;
import java.util.Arrays;

// One's EdgeFade: fades the children toward each edge along its curve, either
// masking their alpha or painting the edge's color over them (from the color's
// own alpha at the outer edge to clear at the inner edge). over a scroll view
// an edge fades only as deep as the content hidden past it, up to its size, and
// edges across the scroll axis don't fade, as on iOS. a platform scroll view's
// scroll changes and each frame the core presents for a scroller it draws
// redraw it, with no script.
final class PeachEdgeFade extends OneNativeBackdropGroup {
  // preset curves sample the functions curves.ts samples
  private static final int SAMPLES = 32;
  private static final int TOP = 0, BOTTOM = 1, LEFT = 2, RIGHT = 3;

  private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.DITHER_FLAG);
  private final Paint mask = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.DITHER_FLAG);
  private final Matrix matrix = new Matrix();
  private final Path clip = new Path();
  // top, bottom, left, right: sizes in px, curves, overlay colors
  private final float[] sizes = new float[4];
  private final String[] curves = new String[4];
  private final int[] colors = new int[4];
  private final Shader[] shaders = new Shader[4];
  // px each edge fades in the last draw, and a scratch read
  private final float[] depths = new float[4];
  private final float[] next = new float[4];
  private boolean overlay;
  private float radius;

  private final ViewTreeObserver.OnScrollChangedListener scrollChanged = this::scrolled;

  PeachEdgeFade(Context context) {
    super(context);
    mask.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.DST_IN));
  }

  // effect_record.h EdgeFade: the four edges in dp, their curves, the radius,
  // whether it paints an overlay and the four colors
  void configure(PeachContainerRecord record) {
    float density = getResources().getDisplayMetrics().density;
    float[] nextSizes = new float[4];
    String[] nextCurves = new String[4];
    int[] nextColors = new int[4];
    for (int edge = 0; edge < 4; edge++) nextSizes[edge] = dp(record) * density;
    for (int edge = 0; edge < 4; edge++) nextCurves[edge] = record.string("smooth");
    radius = dp(record) * density;
    boolean nextOverlay = record.flag();
    for (int edge = 0; edge < 4; edge++) nextColors[edge] = record.color(0);
    for (int edge = 0; edge < 4; edge++) {
      if (shaders[edge] == null || nextOverlay != overlay || !nextCurves[edge].equals(curves[edge])
          || nextColors[edge] != colors[edge])
        shaders[edge] = shader(nextCurves[edge], nextOverlay ? nextColors[edge] : Color.BLACK, nextOverlay);
      sizes[edge] = nextSizes[edge];
      curves[edge] = nextCurves[edge];
      colors[edge] = nextColors[edge];
    }
    overlay = nextOverlay;
    invalidate();
  }

  private static float dp(PeachContainerRecord record) {
    double value = record.number();
    return Double.isNaN(value) ? 0 : (float) value;
  }

  // along x from the outer edge (0) to the inner edge (1): what the mask keeps,
  // or the color an overlay paints
  private static Shader shader(String curve, int color, boolean overlay) {
    float[] visible = visibility(curve);
    int last = visible.length - 1;
    int[] stops = new int[visible.length];
    float[] positions = new float[visible.length];
    for (int index = 0; index <= last; index++) {
      float shown = visible[last - index];
      float alpha = (overlay ? 1 - shown : shown) * Color.alpha(color);
      stops[index] = (Math.round(alpha) << 24) | (color & 0xffffff);
      positions[index] = (float) index / last;
    }
    return new LinearGradient(0, 0, 1, 0, stops, positions, Shader.TileMode.CLAMP);
  }

  // inner (1, visible) to outer (0): a preset name or serialized alphas
  private static float[] visibility(String curve) {
    if (curve.indexOf(',') >= 0) {
      String[] parts = curve.split(",");
      float[] values = new float[parts.length];
      for (int index = 0; index < parts.length; index++)
        values[index] = Math.max(0, Math.min(1, Float.parseFloat(parts[index])));
      return values;
    }
    float[] values = new float[SAMPLES];
    for (int index = 0; index < SAMPLES; index++) {
      double t = index / (double) (SAMPLES - 1);
      double value;
      switch (curve) {
        case "sharp": value = Math.pow(1 - t, 5); break;
        case "gentle": value = Math.pow(1 - t, 2); break;
        case "soft": value = Math.cos(t * Math.PI / 2); break;
        case "smoother": value = 1 - t * t * t * (t * (t * 6 - 15) + 10); break;
        case "linear": value = 1 - t; break;
        default: value = Math.pow(1 - t, 3);
      }
      values[index] = (float) value;
    }
    return values;
  }

  // the content's scroller: the first child, or the one it wraps, as a
  // platform scroll view or a surface the core draws and scrolls
  private View scroller() {
    View first = getChildCount() > 0 ? getChildAt(0) : null;
    View found = scroller(first);
    if (found == null && first instanceof ViewGroup && ((ViewGroup) first).getChildCount() > 0)
      found = scroller(((ViewGroup) first).getChildAt(0));
    return found;
  }

  private static View scroller(View view) {
    if (view instanceof ScrollView || view instanceof HorizontalScrollView) return view;
    if (!(view instanceof ViewGroup)) return null;
    ViewGroup group = (ViewGroup) view;
    for (int index = 0; index < group.getChildCount(); index++)
      if (group.getChildAt(index) instanceof PeachDrawnSurface) return group.getChildAt(index);
    return null;
  }

  // px each edge fades: its size, or over a scroller only as deep as the
  // content hidden past it
  private void readDepths(float[] into) {
    View scroll = scroller();
    if (scroll instanceof PeachDrawnSurface) {
      if (!((PeachDrawnSurface) scroll).hiddenContent(into)) Arrays.fill(into, 0);
    } else if (scroll != null) {
      Arrays.fill(into, 0);
      // a box that scrolls both ways holds its sideways view in the vertical one
      for (View view = scroll; view instanceof ScrollView || view instanceof HorizontalScrollView;
           view = ((ViewGroup) view).getChildAt(0)) readHidden((ViewGroup) view, into);
    }
    for (int edge = 0; edge < 4; edge++)
      into[edge] = scroll == null ? sizes[edge] : Math.min(sizes[edge], Math.max(0, into[edge]));
  }

  // px of content past each edge of a platform scroll view along its axis
  private static void readHidden(ViewGroup scroll, float[] into) {
    View content = scroll.getChildAt(0);
    if (content == null) return;
    if (scroll instanceof HorizontalScrollView) {
      into[LEFT] = scroll.getScrollX();
      into[RIGHT] = content.getRight() - scroll.getScrollX() - (scroll.getWidth() - scroll.getPaddingRight());
    } else {
      into[TOP] = scroll.getScrollY();
      into[BOTTOM] = content.getBottom() - scroll.getScrollY() - (scroll.getHeight() - scroll.getPaddingBottom());
    }
  }

  void scrolled() {
    readDepths(next);
    if (!Arrays.equals(next, depths)) invalidate();
  }

  @Override protected void onAttachedToWindow() {
    super.onAttachedToWindow();
    getViewTreeObserver().addOnScrollChangedListener(scrollChanged);
  }

  @Override protected void onDetachedFromWindow() {
    getViewTreeObserver().removeOnScrollChangedListener(scrollChanged);
    super.onDetachedFromWindow();
  }

  @Override protected void dispatchDraw(Canvas canvas) {
    float width = getWidth(), height = getHeight();
    readDepths(depths);
    boolean fades = false;
    for (float depth : depths) fades |= depth > 0;
    int save = canvas.save();
    if (radius > 0) {
      clip.reset();
      clip.addRoundRect(0, 0, width, height, radius, radius, Path.Direction.CW);
      canvas.clipPath(clip);
    }
    if (!fades) {
      super.dispatchDraw(canvas);
    } else if (overlay) {
      super.dispatchDraw(canvas);
      drawEdges(canvas, paint);
    } else {
      int layer = canvas.saveLayer(0, 0, width, height, null);
      super.dispatchDraw(canvas);
      drawEdges(canvas, mask);
      canvas.restoreToCount(layer);
    }
    canvas.restoreToCount(save);
  }

  private void drawEdges(Canvas canvas, Paint with) {
    float width = getWidth(), height = getHeight();
    for (int edge = 0; edge < 4; edge++) {
      float depth = depths[edge];
      if (depth <= 0) continue;
      switch (edge) {
        case TOP: matrix.setRotate(90); matrix.postScale(1, depth); break;
        case BOTTOM: matrix.setRotate(90); matrix.postScale(1, -depth); matrix.postTranslate(0, height); break;
        case LEFT: matrix.setScale(depth, 1); break;
        default: matrix.setScale(-depth, 1); matrix.postTranslate(width, 0);
      }
      shaders[edge].setLocalMatrix(matrix);
      with.setShader(shaders[edge]);
      switch (edge) {
        case TOP: canvas.drawRect(0, 0, width, depth, with); break;
        case BOTTOM: canvas.drawRect(0, height - depth, width, height, with); break;
        case LEFT: canvas.drawRect(0, 0, depth, height, with); break;
        default: canvas.drawRect(width - depth, 0, width, height, with);
      }
    }
  }
}
