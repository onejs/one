package dev.peach.core;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Build;
import android.view.MotionEvent;
import android.widget.SeekBar;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;

// an html range input as android's own slider. like the date input it counts the
// changes it sends, and takes a value back only once script has seen them all
final class PeachDOMRangeInput extends SeekBar implements SeekBar.OnSeekBarChangeListener {
  // the positions a range with no step, or too fine a one, slides through
  private static final int CONTINUOUS = 1000;

  private final BooleanSupplier canStartTouch;
  private final BiConsumer<String, String> emit;
  private final Drawable track = getProgressDrawable();
  private int revision = -1, eventCount;
  private double value, min, unit;

  static final class Props {
    final int revision, acknowledged;
    final double value, min, max, step;
    final String label, valueText;
    final Integer tint;
    final boolean hidesTrack, disabled;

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
    }
  }

  PeachDOMRangeInput(Context context, BooleanSupplier canStartTouch, BiConsumer<String, String> emit) {
    super(context);
    this.canStartTouch = canStartTouch;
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
    Drawable progress = track;
    if (progress instanceof LayerDrawable)
      progress = ((LayerDrawable) progress).findDrawableByLayerId(android.R.id.progress);
    PeachMount.tint(progress, next.tint);
    PeachMount.tint(getThumb(), next.tint);
    if (next.hidesTrack != (getProgressDrawable() != track))
      setProgressDrawable(next.hidesTrack ? new ColorDrawable(Color.TRANSPARENT) : track);
    setEnabled(!next.disabled);
  }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean()) return false;
    return super.dispatchTouchEvent(event);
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
