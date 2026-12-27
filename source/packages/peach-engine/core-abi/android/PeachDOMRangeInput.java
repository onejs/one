package dev.peach.core;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Build;
import android.view.MotionEvent;
import android.view.TouchDelegate;
import android.view.View;
import android.view.ViewGroup;
import android.widget.SeekBar;
import java.util.Arrays;
import java.util.Collections;
import java.util.function.BiConsumer;

// an html range input as android's own slider. like the date input it counts the
// changes it sends, and takes a value back only once script has seen them all
final class PeachDOMRangeInput extends SeekBar implements SeekBar.OnSeekBarChangeListener {
  // the positions a range with no step, or too fine a one, slides through
  private static final int CONTINUOUS = 1000;

  private final BiConsumer<String, String> emit;
  private int revision = -1, eventCount;
  private double value, min, unit;
  private Integer tint;
  private boolean hidesTrack;
  // the thumb the page draws, or null for the platform's
  private double[] thumb;

  static final class Props {
    final int revision, acknowledged;
    final double value, min, max, step;
    final String label, valueText;
    final Integer tint;
    final boolean hidesTrack, disabled;
    final double[] thumb;

    Props(PeachContainerRecord record) {
      revision = (int) record.number();
      acknowledged = (int) record.number();
      value = record.number();
      min = record.number();
      max = record.number();
      step = record.number();
      label = record.string("");
      valueText = record.string("");
      tint = record.color();
      hidesTrack = record.flag();
      int values = record.count();
      thumb = values == 0 ? null : new double[values];
      for (int index = 0; index < values; index++) thumb[index] = record.number();
      disabled = record.flag();
    }
  }

  PeachDOMRangeInput(Context context, BiConsumer<String, String> emit) {
    super(context);
    this.emit = emit;
    setOnSeekBarChangeListener(this);
  }

  void configure(Props next) {
    if (next.revision != revision) {
      revision = next.revision;
      eventCount = 0;
      value = next.value;
    } else if (next.acknowledged >= eventCount) value = next.value;
    final double span = next.max - next.min;
    min = next.min;
    unit = next.step > 0 && span / next.step <= 100_000 ? next.step : span / CONTINUOUS;
    setMax((int) Math.floor(span / unit + 1e-9));
    setProgress((int) Math.round((value - min) / unit));
    setContentDescription(next.label);
    if (Build.VERSION.SDK_INT >= 30) setStateDescription(next.valueText.isEmpty() ? null : next.valueText);
    showParts(next);
    setEnabled(!next.disabled);
  }

  // a tint colors the parts themselves: one set on the view goes over every part it takes later, the page's thumb too
  private void showParts(Props next) {
    boolean untinted = tint != null && next.tint == null;
    boolean trackBack = !next.hidesTrack && (hidesTrack || untinted);
    boolean thumbBack = next.thumb == null && (thumb != null || untinted);
    boolean drawsThumb = next.thumb != null && !Arrays.equals(next.thumb, thumb);
    if (next.hidesTrack && !hidesTrack) setProgressDrawable(null);
    if (drawsThumb) drawThumb(next.thumb);
    if (trackBack || thumbBack) {
      // a tint taken off leaves a part no colors, so the theme's own come from a new slider
      SeekBar theme = new SeekBar(getContext());
      if (trackBack) setProgressDrawable(theme.getProgressDrawable());
      if (thumbBack) {
        setThumb(theme.getThumb());
        setThumbOffset(theme.getThumbOffset());
        setPadding(theme.getPaddingLeft(), theme.getPaddingTop(), theme.getPaddingRight(), theme.getPaddingBottom());
        if (Build.VERSION.SDK_INT >= 29) setSystemGestureExclusionRects(Collections.emptyList());
      }
    }
    tint = next.tint;
    hidesTrack = next.hidesTrack;
    thumb = next.thumb;
    if (tint != null) {
      if (!hidesTrack) filledPart(getProgressDrawable().mutate()).setTint(tint);
      if (thumb == null) getThumb().mutate().setTint(tint);
    }
    if (!drawsThumb && !trackBack && !thumbBack) return;
    // a slider places its parts as it takes a size, and fades them as its state changes
    onSizeChanged(getWidth(), getHeight(), getWidth(), getHeight());
    refreshDrawableState();
    if (isAttachedToWindow()) reachThumb();
  }

  private static Drawable filledPart(Drawable track) {
    Drawable filled = track instanceof LayerDrawable
        ? ((LayerDrawable) track).findDrawableByLayerId(android.R.id.progress) : null;
    return filled == null ? track : filled;
  }

  // the thumb's values of peach_node_slider_parts
  private void drawThumb(double[] values) {
    float density = getResources().getDisplayMetrics().density;
    int width = (int) Math.round(values[0] * density), height = (int) Math.round(values[1] * density);
    setThumb(width > 0 && height > 0 ? new PageThumb(width, height, values, density) : null);
    // css keeps the thumb's edges inside the track. a slider maps a touch to the length between its paddings
    setThumbOffset(width / 2);
    setPadding(width / 2, 0, width / 2, 0);
  }

  // css rounds the outer edge of a border and fills below it, where android's own shape does both on the border's middle
  private static final class PageThumb extends Drawable {
    private final int width, height, color, borderColor;
    private final float radiusX, radiusY, opacity;
    private final Path fill = new Path(), border = new Path();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int alpha = 255;

    PageThumb(int width, int height, double[] values, float density) {
      this.width = width;
      this.height = height;
      radiusX = (float) values[2] * density;
      radiusY = (float) values[3] * density;
      color = (int) (long) values[5];
      borderColor = (int) (long) values[6];
      opacity = (float) values[7];
      int stroke = values[4] > 0 ? Math.max(1, (int) Math.round(values[4] * density)) : 0;
      // below an opaque border the fill stops short of the edge, which it would tinge
      add(fill, Color.alpha(borderColor) == 255 ? stroke / 2f : 0);
      if (stroke == 0) return;
      border.setFillType(Path.FillType.EVEN_ODD);
      add(border, 0);
      add(border, stroke);
    }

    private void add(Path path, float inset) {
      RectF box = new RectF(inset, inset, width - inset, height - inset);
      if (!box.isEmpty())
        path.addRoundRect(box, Math.max(0, radiusX - inset), Math.max(0, radiusY - inset), Path.Direction.CW);
    }

    @Override public void draw(Canvas canvas) {
      Rect bounds = getBounds();
      int shown = Math.round(opacity * alpha);
      // the thumb fades as one picture
      int saved = shown < 255
          ? canvas.saveLayerAlpha(bounds.left, bounds.top, bounds.right, bounds.bottom, shown) : canvas.save();
      canvas.translate(bounds.left, bounds.top);
      paint.setColor(color);
      canvas.drawPath(fill, paint);
      paint.setColor(borderColor);
      canvas.drawPath(border, paint);
      canvas.restoreToCount(saved);
    }

    @Override public int getIntrinsicWidth() { return width; }

    @Override public int getIntrinsicHeight() { return height; }

    @Override public void setAlpha(int next) {
      alpha = next;
      invalidateSelf();
    }

    @Override public void setColorFilter(ColorFilter filter) {
      paint.setColorFilter(filter);
      invalidateSelf();
    }

    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
  }

  @Override protected void onAttachedToWindow() {
    super.onAttachedToWindow();
    reachThumb();
  }

  private void reachThumb() {
    if (thumb == null || !(getParent() instanceof ViewGroup)) return;
    ViewGroup parent = (ViewGroup) getParent();
    if (!(parent.getTouchDelegate() instanceof ThumbReach)) parent.setTouchDelegate(new ThumbReach(parent));
  }

  // a page's thumb can be higher than its input, and android hands a view no touch outside its own box
  private static final class ThumbReach extends TouchDelegate {
    private final ViewGroup parent;
    private PeachDOMRangeInput held;

    ThumbReach(ViewGroup parent) {
      super(new Rect(), parent);
      this.parent = parent;
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
      int action = event.getActionMasked();
      if (action == MotionEvent.ACTION_DOWN) held = thumbAt(event.getX(), event.getY());
      if (held == null) return false;
      float x = held.getX(), y = held.getY();
      event.offsetLocation(-x, -y);
      boolean handled = held.dispatchTouchEvent(event);
      event.offsetLocation(x, y);
      if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) held = null;
      return handled;
    }

    private PeachDOMRangeInput thumbAt(float x, float y) {
      for (int index = parent.getChildCount() - 1; index >= 0; index--) {
        View child = parent.getChildAt(index);
        if (!(child instanceof PeachDOMRangeInput) || child.getVisibility() != View.VISIBLE) continue;
        PeachDOMRangeInput input = (PeachDOMRangeInput) child;
        if (input.thumb != null && input.getThumb() != null
            && input.getThumb().getBounds().contains((int) (x - child.getX()), (int) (y - child.getY()))) return input;
      }
      return null;
    }
  }

  // android keeps the back gesture off its thumb. a page that shows none here draws one anywhere in the input
  @Override protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
    super.onSizeChanged(width, height, oldWidth, oldHeight);
    if (thumb != null && Build.VERSION.SDK_INT >= 29)
      setSystemGestureExclusionRects(getThumb() == null
          ? Collections.singletonList(new Rect(0, 0, width, height)) : Collections.emptyList());
  }

  @Override public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
    if (!fromUser) return;
    final double next = min + progress * unit;
    if (next == value) return;
    value = next;
    eventCount++;
    emit.accept("change", "{\"value\":" + next + ",\"eventCount\":" + eventCount
        + ",\"revision\":" + revision + "}");
  }

  @Override public void onStartTrackingTouch(SeekBar bar) {}

  @Override public void onStopTrackingTouch(SeekBar bar) {}
}
