package dev.peach.core;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.PorterDuff;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.RippleDrawable;
import android.view.ContextThemeWrapper;
import android.view.MotionEvent;
import android.view.View;
import androidx.appcompat.widget.SwitchCompat;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import org.json.JSONObject;

final class PeachSwitch extends SwitchCompat {
  private final Runnable takeTouch;
  private final BooleanSupplier canStartTouch;
  private final Consumer<Boolean> change;
  private Integer onTint;
  private Integer offTint;
  private boolean changeAllowed = true;
  private int backgroundColor;

  PeachSwitch(Context context, Runnable takeTouch, BooleanSupplier canStartTouch, Consumer<Boolean> change) {
    super(themed(context));
    this.takeTouch = takeTouch;
    this.canStartTouch = canStartTouch;
    this.change = change;
    setShowText(false);
  }

  private static Context themed(Context context) {
    return new ContextThemeWrapper(context, androidx.appcompat.R.style.Theme_AppCompat_DayNight_NoActionBar);
  }

  static double[] size(Context context) {
    SwitchCompat view = new SwitchCompat(themed(context));
    view.setShowText(false);
    int unspecified = View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED);
    view.measure(unspecified, unspecified);
    float density = context.getResources().getDisplayMetrics().density;
    return new double[] {view.getMeasuredWidth() / density, view.getMeasuredHeight() / density};
  }

  void configure(JSONObject props) {
    onTint = color(props, "onTint");
    offTint = color(props, "offTint");
    tint(getThumbDrawable(), color(props, "thumbTint"));
    setEnabled(!props.optBoolean("disabled"));
    super.setChecked(props.optBoolean("value"));
    tint(getTrackDrawable(), isChecked() ? onTint : offTint);
    changeAllowed = true;
  }

  @Override public void setChecked(boolean checked) {
    if (change == null || !changeAllowed || checked == isChecked()) {
      super.setChecked(change == null ? checked : isChecked());
      return;
    }
    changeAllowed = false;
    super.setChecked(checked);
    tint(getTrackDrawable(), checked ? onTint : offTint);
    change.accept(checked);
  }

  @Override public void setBackgroundColor(int color) {
    if (backgroundColor == color) return;
    backgroundColor = color;
    ColorStateList ripple = ColorStateList.valueOf(color);
    setBackground(new RippleDrawable(ripple, new ColorDrawable(color), null));
  }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean()) return false;
    boolean handled = super.dispatchTouchEvent(event);
    if (handled && isEnabled()) takeTouch.run();
    return handled;
  }

  private static Integer color(JSONObject props, String key) {
    Number value = props.opt(key) instanceof Number ? (Number) props.opt(key) : null;
    return value == null ? null : value.intValue();
  }

  private static void tint(Drawable drawable, Integer color) {
    if (drawable == null) return;
    if (color == null) drawable.clearColorFilter();
    else drawable.setColorFilter(color, PorterDuff.Mode.MULTIPLY);
  }
}
