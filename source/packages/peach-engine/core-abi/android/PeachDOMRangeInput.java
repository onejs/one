package dev.peach.core;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Build;
import android.view.MotionEvent;
import android.widget.FrameLayout;
import android.widget.SeekBar;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;

// an html range input as android's own slider. like the date input it counts the
// changes it sends, and takes a value back only once script has seen them all
final class PeachDOMRangeInput extends SeekBar implements SeekBar.OnSeekBarChangeListener {
  // the positions a range with no step, or too fine a one, slides through
  private static final int CONTINUOUS = 1000;

  // takes where the control stands, from 0 to 1, and gives the width in pixels of the thumb the page draws, then
  // whether the input runs from the right
  interface Position { void place(double position, double[] thumb); }

  private final BooleanSupplier canStartTouch;
  private final BiConsumer<String, String> emit;
  private final Position position;
  private final double[] pageThumb = new double[2];
  private final int left = getPaddingLeft(), right = getPaddingRight();
  // the track and the thumb the page draws. a seek bar holds no views, so it draws them itself
  private FrameLayout parts;
  private boolean clipsParts;
  private final Drawable track = getProgressDrawable(), thumb = getThumb();
  private int revision = -1, eventCount;
  private double value, min, unit, span;

  static final class Props {
    final int revision, acknowledged;
    final double value, min, max, step;
    final String label, valueText;
    final Integer tint;
    final boolean hidesTrack, hidesThumb, disabled;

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
      disabled = record.flag();
      hidesThumb = record.flag();
    }
  }

  PeachDOMRangeInput(Context context, BooleanSupplier canStartTouch, BiConsumer<String, String> emit,
      Position position) {
    super(context);
    this.canStartTouch = canStartTouch;
    this.emit = emit;
    this.position = position;
    setOnSeekBarChangeListener(this);
  }

  void configure(Props next) {
    if (next.revision != revision) {
      revision = next.revision;
      eventCount = 0;
      value = next.value;
    } else if (next.acknowledged >= eventCount) value = next.value;
    span = next.max - next.min;
    min = next.min;
    unit = next.step > 0 && span / next.step <= 100_000 ? next.step : span / CONTINUOUS;
    setMax((int) Math.floor(span / unit + 1e-9));
    setProgress((int) Math.round((value - min) / unit));
    setContentDescription(next.label);
    if (Build.VERSION.SDK_INT >= 30) setStateDescription(next.valueText.isEmpty() ? null : next.valueText);
    Drawable progress = track;
    if (progress instanceof LayerDrawable)
      progress = ((LayerDrawable) progress).findDrawableByLayerId(android.R.id.progress);
    PeachMount.tint(progress, next.tint);
    PeachMount.tint(thumb, next.tint);
    if (next.hidesTrack != (getProgressDrawable() != track))
      setProgressDrawable(next.hidesTrack ? new ColorDrawable(Color.TRANSPARENT) : track);
    if (next.hidesThumb != (getThumb() != thumb)) showThumb(!next.hidesThumb);
    place();
    setEnabled(!next.disabled);
  }

  private void showThumb(boolean shows) {
    GradientDrawable clear = new GradientDrawable();
    clear.setSize(thumb.getIntrinsicWidth(), thumb.getIntrinsicHeight());
    final int offset = getThumbOffset();
    setThumb(shows ? thumb : clear);
    setThumbOffset(offset);
    if (!shows) return;
    setPadding(left, getPaddingTop(), right, getPaddingBottom());
    setLayoutDirection(LAYOUT_DIRECTION_INHERIT);
  }

  // moves the page's thumb with the control, and has a finger reach the values where that thumb shows them
  private void place() {
    if (getThumb() == thumb || span <= 0) return;
    position.place(getProgress() * unit / span, pageThumb);
    final int half = (int) Math.round(pageThumb[0] / 2);
    // a thumb without a width of its own is as wide as its track, which leaves a finger no way to go
    final boolean moves = half > 0 && 2 * half < getWidth();
    final int start = moves ? half : left, end = moves ? half : right;
    if (getPaddingLeft() != start || getPaddingRight() != end)
      setPadding(start, getPaddingTop(), end, getPaddingBottom());
    final int direction = pageThumb[1] != 0 ? LAYOUT_DIRECTION_RTL : LAYOUT_DIRECTION_LTR;
    if (getLayoutDirection() != direction) setLayoutDirection(direction);
  }

  FrameLayout parts() {
    if (parts == null) {
      parts = new FrameLayout(getContext());
      // a thumb reaches past its track
      parts.setClipChildren(false);
    }
    return parts;
  }

  // the parts come after the input's own publish, so it keeps whether they are cut at its padding box
  void clipParts(boolean clips) {
    if (clipsParts == clips) return;
    clipsParts = clips;
    invalidate();
  }

  // the parts are in no window, so none of them can ask for a drawing
  void partsChanged() { invalidate(); }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    super.onLayout(changed, left, top, right, bottom);
    place();
  }

  @Override protected void onDraw(Canvas canvas) {
    if (parts != null && parts.getChildCount() > 0) {
      parts.measure(MeasureSpec.makeMeasureSpec(getWidth(), MeasureSpec.EXACTLY),
          MeasureSpec.makeMeasureSpec(getHeight(), MeasureSpec.EXACTLY));
      parts.layout(0, 0, getWidth(), getHeight());
      final int saved = canvas.save();
      if (clipsParts) {
        if (getBackground() instanceof PeachBackground) ((PeachBackground) getBackground()).clip(canvas);
        else canvas.clipRect(0, 0, getWidth(), getHeight());
      }
      parts.draw(canvas);
      canvas.restoreToCount(saved);
    }
    super.onDraw(canvas);
  }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
      if (!canStartTouch.getAsBoolean()) return false;
      place();
    }
    return super.dispatchTouchEvent(event);
  }

  @Override public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
    if (!fromUser) return;
    place();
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
